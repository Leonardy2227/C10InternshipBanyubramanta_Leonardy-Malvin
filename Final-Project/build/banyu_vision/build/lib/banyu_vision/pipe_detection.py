#!/usr/bin/env python3
"""Detektor pipa untuk docking horizontal (dual-backend: OpenCV default atau YOLO).

Default topic (prefix /pipe):
  sub  /front_camera/image_raw   sensor_msgs/Image
  pub  /pipe/detection           std_msgs/Float32MultiArray
                                 [visible, cx, cy, w, h, img_w, img_h, conf]
  pub  /pipe/debug_image         sensor_msgs/Image (garis vertikal tengah + posisi pipa)

Mode `backend`:
  - 'opencv' (default): langsung jalan tanpa training, mendeteksi batang pipa
    vertikal gelap di depan dinding kolam terang.
  - 'yolo'            : pakai model YOLO `model_path` setelah training best.pt.
"""
import cv2
import numpy as np
import rclpy
from cv_bridge import CvBridge
from rclpy.node import Node
from rclpy.qos import qos_profile_sensor_data
from sensor_msgs.msg import Image
from std_msgs.msg import Float32MultiArray


class PipeDetector(Node):
    def __init__(self):
        super().__init__('pipe_detector')

        self.declare_parameter('backend', 'opencv')
        self.declare_parameter(
            'model_path',
            '/home/leonardy/WS-ROS2-MINI-ROV/training/pipe_detection/runs/detect/weights/best.pt')
        self.declare_parameter('image_topic', '/front_camera/image_raw')
        self.declare_parameter('topic_prefix', '/pipe')
        self.declare_parameter('conf', 0.5)
        self.declare_parameter('imgsz', 640)
        self.declare_parameter('align_ratio', 0.08)
        self.declare_parameter('target_x', 0.0)

        # Parameter deteksi OpenCV (batang vertikal kontras)
        self.declare_parameter('polarity', 'bright')
        self.declare_parameter('min_width_px', 3)
        self.declare_parameter('min_height_ratio', 0.15)
        self.declare_parameter('max_width_ratio', 0.15)
        self.declare_parameter('min_aspect', 2.5)
        self.declare_parameter('thresh_c', 14)
        self.declare_parameter('block_size', 151)

        p = self.get_parameter
        self.backend = str(p('backend').value).strip().lower()
        self.model_path = str(p('model_path').value)
        self.conf = float(p('conf').value)
        self.imgsz = int(p('imgsz').value)
        self.align_ratio = float(p('align_ratio').value)
        self.target_x = float(p('target_x').value)

        polarity = str(p('polarity').value).strip().lower()
        self.polarity = polarity if polarity in ('bright', 'dark', 'both') else 'bright'
        self.min_width_px = max(1, int(p('min_width_px').value))
        self.min_height_ratio = float(p('min_height_ratio').value)
        self.max_width_ratio = float(p('max_width_ratio').value)
        self.min_aspect = float(p('min_aspect').value)
        self.thresh_c = int(p('thresh_c').value)
        bs = int(p('block_size').value)
        self.block_size = bs if bs % 2 == 1 and bs >= 3 else 151

        prefix = str(p('topic_prefix').value).rstrip('/')
        self.detection_topic = prefix + '/detection'
        self.debug_topic = prefix + '/debug_image'

        self.model = None
        if self.backend == 'yolo':
            from ultralytics import YOLO
            self.model = YOLO(self.model_path)
            self.get_logger().info(
                f"Backend YOLO | model: {self.model_path} | kelas: {self.model.names}")
        else:
            self.backend = 'opencv'
            self.get_logger().info(
                f"Backend OpenCV (polarity={self.polarity}) | topic: {p('image_topic').value} -> {self.detection_topic}")

        self.bridge = CvBridge()
        self.sub = self.create_subscription(
            Image, p('image_topic').value, self.on_image, qos_profile_sensor_data)
        self.pub_det = self.create_publisher(Float32MultiArray, self.detection_topic, 10)
        self.pub_dbg = self.create_publisher(Image, self.debug_topic, 1)

    @staticmethod
    def _class_name(names, idx):
        if isinstance(names, dict):
            return str(names.get(idx, idx))
        try:
            return str(names[idx])
        except Exception:
            return str(idx)

    def _detect_opencv(self, frame):
        """Deteksi batang pipa vertikal paling dominan memakai kontras latar horizontal."""
        h_img, w_img = frame.shape[:2]
        gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
        blur = cv2.GaussianBlur(gray, (3, 3), 0)
        local_mean = cv2.blur(blur, (self.block_size, 1))
        row_med = np.median(blur, axis=1, keepdims=True).astype(np.uint8)

        masks = []
        if self.polarity in ('bright', 'both'):
            # Pakai max(local_mean, row_med) agar area dinding di dalam huruf hitam tidak dianggap puncak terang.
            bg_b = np.maximum(local_mean, row_med)
            diff_b = blur.astype(np.int16) - bg_b.astype(np.int16)
            masks.append((diff_b >= self.thresh_c).astype(np.uint8) * 255)
        if self.polarity in ('dark', 'both'):
            bg_d = np.minimum(local_mean, row_med)
            diff_d = bg_d.astype(np.int16) - blur.astype(np.int16)
            masks.append((diff_d >= self.thresh_c).astype(np.uint8) * 255)

        k_close = cv2.getStructuringElement(cv2.MORPH_RECT, (3, 15))
        k_open = cv2.getStructuringElement(cv2.MORPH_RECT, (2, 9))
        max_contour_w = max(0.25, self.max_width_ratio) * w_img

        best = None  # (score, label, conf, x1, y1, x2, y2)
        for raw_mask in masks:
            mask = cv2.morphologyEx(raw_mask, cv2.MORPH_CLOSE, k_close)
            mask = cv2.morphologyEx(mask, cv2.MORPH_OPEN, k_open)
            contours, _ = cv2.findContours(mask, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
            for cnt in contours:
                x, y, bw, bh = cv2.boundingRect(cnt)
                if bh < self.min_height_ratio * h_img:
                    continue
                if bw < self.min_width_px or bw > max_contour_w:
                    continue

                roi = mask[y:y + bh, x:x + bw]
                valid_rows = np.flatnonzero(np.count_nonzero(roi, axis=1) > 0)
                if valid_rows.size / float(bh) < 0.70:
                    continue

                first_c = np.argmax(roi[valid_rows] > 0, axis=1)
                last_c = bw - 1 - np.argmax(roi[valid_rows, ::-1] > 0, axis=1)
                cx = float(x + np.median(0.5 * (first_c + last_c)))
                shaft_w = float(np.median(last_c - first_c + 1))

                if shaft_w < self.min_width_px or shaft_w > self.max_width_ratio * w_img:
                    continue
                if bh / float(max(shaft_w, 1.0)) < self.min_aspect:
                    continue

                area = cv2.contourArea(cnt)
                fill = area / float(max(bw * bh, 1))
                # Kait L di dasar pipa bisa memperlebar bw jauh melebihi shaft_w, jadi pakai batas fill longgar + cek shaft_fill.
                if fill < 0.08:
                    continue

                half_w = max(shaft_w / 2.0, 2.0)
                x1 = max(0, int(round(cx - half_w)))
                x2 = min(w_img - 1, int(round(cx + half_w)))
                y1 = y
                y2 = y + bh

                shaft_fill = min(1.0, area / float(max(shaft_w * bh, 1.0)))
                if shaft_fill < 0.40:
                    continue
                score = (bh / float(h_img)) * shaft_fill
                conf = min(1.0, max(0.5, score * 1.5))
                if best is None or score > best[0]:
                    best = (score, 'pipe', conf, x1, y1, x2, y2)

        if best is None:
            return None
        _, label, conf, x1, y1, x2, y2 = best
        return (label, conf, x1, y1, x2, y2)

    def _detect_yolo(self, frame):
        res = self.model.predict(
            frame, conf=self.conf, imgsz=self.imgsz, verbose=False)[0]
        boxes = res.boxes
        if len(boxes) == 0:
            return None
        i = int(boxes.conf.argmax())
        x1, y1, x2, y2 = map(int, boxes.xyxy[i].tolist())
        conf = float(boxes.conf[i])
        cls_name = self._class_name(res.names, int(boxes.cls[i]))
        return (cls_name, conf, x1, y1, x2, y2)

    def detect(self, frame):
        """Kembalikan (label, conf, x1, y1, x2, y2) atau None."""
        if self.backend == 'yolo':
            return self._detect_yolo(frame)
        return self._detect_opencv(frame)

    def annotate(self, frame, result):
        """Gambar garis vertikal target frame dan posisi pipa; kembalikan Array deteksi."""
        h, w = frame.shape[:2]
        target_x_px = max(0, min(w - 1, int(round((1.0 + self.target_x) * (w / 2.0)))))

        det = Float32MultiArray()
        det.data = [0.0, 0.0, 0.0, 0.0, 0.0, float(w), float(h), 0.0]

        # Garis vertikal hijau penuh di tengah target layar untuk panduan docking di rqt_image_view.
        cv2.line(frame, (target_x_px, 0), (target_x_px, h - 1), (0, 255, 0), 2)

        aligned = False
        if result is not None:
            cls_name, conf, x1, y1, x2, y2 = result
            cx = (x1 + x2) / 2.0
            cy = (y1 + y2) / 2.0
            bw = float(x2 - x1)
            bh = float(y2 - y1)
            err_x = (cx - w / 2.0) / (w / 2.0) - self.target_x
            aligned = abs(err_x) <= self.align_ratio

            det.data = [1.0, float(cx), float(cy), bw, bh, float(w), float(h), float(conf)]

            box_color = (0, 255, 0) if aligned else (0, 165, 255)
            cx_px = int(round(cx))
            cy_px = int(round(cy))
            cv2.rectangle(frame, (x1, y1), (x2, y2), box_color, 2)
            cv2.line(frame, (cx_px, y1), (cx_px, y2), (255, 200, 0), 2)
            cv2.circle(frame, (cx_px, cy_px), 4, box_color, -1)
            cv2.line(frame, (target_x_px, cy_px), (cx_px, cy_px), box_color, 2)
            tag = f'{cls_name} {conf:.2f} err={err_x:+.2f}' + (' OK' if aligned else '')
            cv2.putText(
                frame, tag,
                (x1, max(18, y1 - 8)), cv2.FONT_HERSHEY_SIMPLEX, 0.6, box_color, 2)

        status = 'ALIGNED' if aligned else ('TRACKING' if result is not None else 'NO PIPE')
        hud_color = (0, 255, 0) if aligned else ((0, 165, 255) if result is not None else (0, 0, 255))
        cv2.putText(
            frame, f'[{self.backend.upper()}] {status}',
            (10, 24), cv2.FONT_HERSHEY_SIMPLEX, 0.6, hud_color, 2)

        return det

    def on_image(self, msg):
        frame = self.bridge.imgmsg_to_cv2(msg, 'bgr8')
        result = self.detect(frame)
        det = self.annotate(frame, result)

        self.pub_det.publish(det)
        dbg = self.bridge.cv2_to_imgmsg(frame, 'bgr8')
        dbg.header = msg.header
        self.pub_dbg.publish(dbg)


def main(args=None):
    rclpy.init(args=args)
    node = PipeDetector()
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        if rclpy.ok():
            rclpy.shutdown()


if __name__ == '__main__':
    main()
