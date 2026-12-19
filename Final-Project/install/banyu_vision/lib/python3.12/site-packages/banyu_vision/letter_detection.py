#!/usr/bin/env python3
"""Detektor huruf generik (YOLO) untuk kamera depan.

Default topic (prefix /letter):
  sub  /front_camera/image_raw   sensor_msgs/Image
  pub  /letter/detection         std_msgs/Float32MultiArray
                                 [visible, cx, cy, w, h, img_w, img_h, conf]
                                 (setiap frame, termasuk saat tidak ada deteksi)
  pub  /letter/debug_image       sensor_msgs/Image
  pub  /letter/result            std_msgs/String (nama kelas, setelah konfirmasi)

Node ini generik: ganti model_path, image_topic, class_name, dan topic_prefix
lewat parameter/launch tanpa mengubah kode. Kalau class_name kosong, deteksi
dengan confidence tertinggi (kelas apa pun) yang dipakai.
"""
import rclpy
from rclpy.node import Node
from rclpy.qos import qos_profile_sensor_data
from sensor_msgs.msg import Image
from std_msgs.msg import Float32MultiArray, String
from cv_bridge import CvBridge
import cv2
from ultralytics import YOLO


class LetterDetector(Node):
    def __init__(self):
        super().__init__('letter_detector')

        self.declare_parameter(
            'model_path',
            '/home/leonardy/WS-ROS2-MINI-ROV/training/huruf_detection/runs/detect/weights/best.pt')
        self.declare_parameter('image_topic', '/front_camera/image_raw')
        self.declare_parameter('topic_prefix', '/letter')
        self.declare_parameter('class_name', 'A')  # kosong = kelas apa pun
        self.declare_parameter('conf', 0.5)
        self.declare_parameter('imgsz', 640)
        self.declare_parameter('confirm_count', 2)
        self.declare_parameter('target_x', 0.20)
        self.declare_parameter('min_err_x', 0.15)
        self.declare_parameter('max_err_x', 0.65)

        p = self.get_parameter
        self.conf = float(p('conf').value)
        self.imgsz = int(p('imgsz').value)
        self.target = str(p('class_name').value).strip()
        self.confirm_n = max(1, int(p('confirm_count').value))
        self.target_x = float(p('target_x').value)
        self.min_err_x = float(p('min_err_x').value)
        self.max_err_x = float(p('max_err_x').value)

        prefix = str(p('topic_prefix').value).rstrip('/')
        self.detection_topic = prefix + '/detection'
        self.debug_topic = prefix + '/debug_image'
        self.result_topic = prefix + '/result'

        self.model = YOLO(p('model_path').value)
        self.bridge = CvBridge()

        self.last_name = ''
        self.same_count = 0

        self.sub = self.create_subscription(
            Image, p('image_topic').value, self.on_image, qos_profile_sensor_data)
        self.pub_det = self.create_publisher(
            Float32MultiArray, self.detection_topic, 10)
        self.pub_dbg = self.create_publisher(Image, self.debug_topic, 1)
        self.pub_res = self.create_publisher(String, self.result_topic, 10)

        self.get_logger().info(
            f"Model: {p('model_path').value} | topic: {p('image_topic').value} | "
            f"target: '{self.target or '*'}' | det: {self.detection_topic}")
        # Cetak daftar kelas model untuk verifikasi kesesuaian target.
        self.get_logger().info(f"Kelas model: {self.model.names}")

    @staticmethod
    def _class_name(names, idx):
        if isinstance(names, dict):
            return str(names.get(idx, idx))
        try:
            return str(names[idx])
        except Exception:
            return str(idx)

    def _matches_target(self, name):
        """Cocokkan target dengan nama kelas (mis. 'A' cocok dengan 'huruf A')."""
        if not self.target:
            return True
        name_l = name.strip().lower()
        target_l = self.target.strip().lower()
        return name_l == target_l or name_l.endswith(' ' + target_l)

    def on_image(self, msg):
        frame = self.bridge.imgmsg_to_cv2(msg, 'bgr8')
        h, w = frame.shape[:2]

        res = self.model.predict(
            frame, conf=self.conf, imgsz=self.imgsz, verbose=False)[0]
        boxes = res.boxes

        det = Float32MultiArray()
        det.data = [0.0, 0.0, 0.0, 0.0, 0.0, float(w), float(h), 0.0]

        best = None  # (score, name, x1, y1, x2, y2)
        if len(boxes) > 0:
            for box in boxes:
                cls_idx = int(box.cls[0])
                name = self._class_name(res.names, cls_idx)
                x1, y1, x2, y2 = map(int, box.xyxy[0].tolist())
                if not self._matches_target(name):
                    # kotak non-target digambar abu-abu untuk debug
                    cv2.rectangle(frame, (x1, y1), (x2, y2), (160, 160, 160), 1)
                    continue
                score = float(box.conf[0])
                if best is None or score > best[0]:
                    best = (score, name, x1, y1, x2, y2)

        line_x_px = max(0, min(w - 1, int(round((1.0 + self.target_x) * (w / 2.0)))))
        cv2.line(frame, (line_x_px, 0), (line_x_px, h - 1), (0, 255, 0), 2)
        cv2.putText(
            frame, '60/40', (min(w - 65, line_x_px + 6), 22),
            cv2.FONT_HERSHEY_SIMPLEX, 0.55, (0, 255, 0), 2)

        if best is not None:
            score, name, x1, y1, x2, y2 = best
            cx = (x1 + x2) / 2.0
            cy = (y1 + y2) / 2.0
            err_x = (cx - w / 2.0) / (w / 2.0)
            in_zone = (self.min_err_x <= err_x <= self.max_err_x)

            det.data[0] = 1.0
            det.data[1] = float(cx)
            det.data[2] = float(cy)
            det.data[3] = float(x2 - x1)
            det.data[4] = float(y2 - y1)
            det.data[7] = score

            box_color = (0, 255, 0) if in_zone else (0, 165, 255)
            cx_px = int(round(cx))
            cy_px = int(round(cy))
            cv2.rectangle(frame, (x1, y1), (x2, y2), box_color, 2)
            cv2.circle(frame, (cx_px, cy_px), 4, box_color, -1)
            cv2.line(frame, (line_x_px, cy_px), (cx_px, cy_px), box_color, 2)
            tag = f'{name} {score:.2f} err={err_x:+.2f}' + (' OK' if in_zone else '')
            cv2.putText(frame, tag, (x1, max(15, y1 - 8)),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.6, box_color, 2)

            # Konfirmasi sederhana supaya /letter/result tidak spam.
            if name == self.last_name:
                self.same_count += 1
            else:
                self.last_name, self.same_count = name, 1
            if self.same_count == self.confirm_n:
                self.pub_res.publish(String(data=name))
                self.get_logger().info(f'Huruf terdeteksi: {name}')
        else:
            self.last_name = ''
            self.same_count = 0

        self.pub_det.publish(det)
        dbg = self.bridge.cv2_to_imgmsg(frame, 'bgr8')
        dbg.header = msg.header
        self.pub_dbg.publish(dbg)


def main(args=None):
    rclpy.init(args=args)
    node = LetterDetector()
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        rclpy.shutdown()


if __name__ == '__main__':
    main()
