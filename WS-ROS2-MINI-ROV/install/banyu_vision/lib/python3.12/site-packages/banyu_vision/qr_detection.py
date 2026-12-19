#!/usr/bin/env python3
"""YOLO (best.pt) deteksi QR -> crop -> OpenCV decode.

Topic:
  sub  <image_topic>        sensor_msgs/Image   (default /bottom_camera/image_raw)
  pub  /qr/detection        std_msgs/Float32MultiArray
                            [visible, cx, cy, w, h, img_w, img_h, conf]
                            (dikirim setiap frame, termasuk saat tidak ada QR)
  pub  /qr/debug_image      sensor_msgs/Image   (frame + bounding box, lihat di rqt_image_view)
  pub  /qr/result           std_msgs/String     (isi QR, sekali setelah terkonfirmasi)
  pub  /qr/cmd_vel          geometry_msgs/Twist (SARAN gerak mendekat, belum terhubung ke MAVROS)
"""
import rclpy
from rclpy.node import Node
from rclpy.qos import qos_profile_sensor_data
from sensor_msgs.msg import Image
from std_msgs.msg import Float32MultiArray, String
from geometry_msgs.msg import Twist
from cv_bridge import CvBridge
import cv2
from ultralytics import YOLO


class QRDetector(Node):
    def __init__(self):
        super().__init__('qr_detector')

        self.declare_parameter('model_path', '/home/leonardy/WS-ROS2-MINI-ROV/training/qr_detection/runs/detect/weights/best.pt')
        self.declare_parameter('image_topic', '/bottom_camera/image_raw')
        self.declare_parameter('detection_topic', '/qr/detection')
        self.declare_parameter('result_topic', '/qr/result')
        self.declare_parameter('debug_topic', '/qr/debug_image')
        self.declare_parameter('conf', 0.5)
        self.declare_parameter('imgsz', 640)
        self.declare_parameter('pad_ratio', 0.15)        # padding crop (quiet zone)
        self.declare_parameter('stop_width_ratio', 0.35)  # berhenti maju jika lebar box >= 35% lebar frame
        self.declare_parameter('confirm_count', 2)        # decode harus sama N kali berturut-turut
        self.declare_parameter('k_yaw', 0.8)
        self.declare_parameter('k_forward', 0.3)
        self.declare_parameter('align_ratio', 0.05)
        self.declare_parameter('target_x', 0.0)

        p = self.get_parameter
        self.conf = p('conf').value 
        self.imgsz = p('imgsz').value
        self.pad_ratio = p('pad_ratio').value
        self.stop_ratio = p('stop_width_ratio').value
        self.confirm_n = p('confirm_count').value
        self.k_yaw = p('k_yaw').value
        self.k_fwd = p('k_forward').value
        self.align_ratio = float(p('align_ratio').value)
        self.target_x = float(p('target_x').value)

        self.model = YOLO(p('model_path').value)
        self.bridge = CvBridge()
        self.qr = cv2.QRCodeDetector()

        self.last_text = ''
        self.same_count = 0
        self.last_pub_text = ''
        # Jangan latch "done" permanen agar run AUTO berikutnya tetap menerima /qr/result.

        self.sub = self.create_subscription(
            Image, p('image_topic').value, self.on_image, qos_profile_sensor_data)
        self.pub_det = self.create_publisher(
            Float32MultiArray, p('detection_topic').value, 10)
        self.pub_dbg = self.create_publisher(Image, p('debug_topic').value, 1)
        self.pub_res = self.create_publisher(String, p('result_topic').value, 10)
        self.pub_cmd = self.create_publisher(Twist, '/qr/cmd_vel', 10)

        self.get_logger().info(f"Model: {p('model_path').value} | topic: {p('image_topic').value}")
        self.get_logger().info(f"Kelas model: {self.model.names}")

    @staticmethod
    def _class_name(names, idx):
        if isinstance(names, dict):
            return str(names.get(idx, idx))
        try:
            return str(names[idx])
        except Exception:
            return str(idx)

    # ------------------------------------------------------------------
    def decode(self, crop):
        """Coba decode; kalau gagal, fallback border putih + upscale + CLAHE / Otsu."""
        if crop is None or crop.size == 0 or crop.shape[0] < 10 or crop.shape[1] < 10:
            return ''
        try:
            text, _, _ = self.qr.detectAndDecode(crop)
            if text:
                return text
        except cv2.error:
            pass
        try:
            bordered = cv2.copyMakeBorder(
                crop, 16, 16, 16, 16, cv2.BORDER_CONSTANT, value=(255, 255, 255))
            gray = cv2.cvtColor(bordered, cv2.COLOR_BGR2GRAY)
            up2 = cv2.resize(gray, None, fx=2.0, fy=2.0, interpolation=cv2.INTER_CUBIC)
            clahe = cv2.createCLAHE(clipLimit=2.0, tileGridSize=(8, 8)).apply(up2)
            text, _, _ = self.qr.detectAndDecode(clahe)
            if text:
                return text
        except cv2.error:
            pass
        try:
            bordered = cv2.copyMakeBorder(
                crop, 16, 16, 16, 16, cv2.BORDER_CONSTANT, value=(255, 255, 255))
            gray = cv2.cvtColor(bordered, cv2.COLOR_BGR2GRAY)
            up3 = cv2.resize(gray, None, fx=3.0, fy=3.0, interpolation=cv2.INTER_CUBIC)
            _, otsu = cv2.threshold(up3, 0, 255, cv2.THRESH_BINARY + cv2.THRESH_OTSU)
            text, _, _ = self.qr.detectAndDecode(otsu)
            if text:
                return text
            if hasattr(self.qr, 'detectAndDecodeCurved'):
                text, _, _ = self.qr.detectAndDecodeCurved(otsu)
                if text:
                    return text
            return ''
        except cv2.error:
            return ''

    def on_image(self, msg):
        frame = self.bridge.imgmsg_to_cv2(msg, 'bgr8')
        h, w = frame.shape[:2]

        res = self.model.predict(frame, conf=self.conf, imgsz=self.imgsz, verbose=False)[0]
        boxes = res.boxes

        cmd = Twist()

        # [visible, cx, cy, w, h, img_w, img_h, conf] — selalu dikirim,
        # termasuk frame tanpa deteksi, supaya node BT bisa mendebounce.
        det = Float32MultiArray()
        det.data = [0.0, 0.0, 0.0, 0.0, 0.0, float(w), float(h), 0.0]

        target_x_px = max(0, min(w - 1, int(round((1.0 + self.target_x) * (w / 2.0)))))
        cv2.line(frame, (target_x_px, 0), (target_x_px, h - 1), (0, 255, 0), 2)

        aligned = False
        has_det = len(boxes) > 0
        if has_det:
            # ambil deteksi dengan confidence tertinggi
            i = int(boxes.conf.argmax())
            x1, y1, x2, y2 = map(int, boxes.xyxy[i].tolist())
            score = float(boxes.conf[i])
            bw = x2 - x1
            cx = (x1 + x2) / 2.0
            cy = (y1 + y2) / 2.0

            det.data[0] = 1.0
            det.data[1] = float(cx)
            det.data[2] = float(cy)
            det.data[3] = float(x2 - x1)
            det.data[4] = float(y2 - y1)
            det.data[7] = score

            # --- saran gerak (visual servoing sederhana) ---
            err_x = (cx - w / 2.0) / (w / 2.0) - self.target_x
            aligned = abs(err_x) <= self.align_ratio
            width_ratio = bw / float(w)
            cmd.angular.z = -self.k_yaw * err_x
            if width_ratio < self.stop_ratio:
                cmd.linear.x = self.k_fwd

            # --- decode di crop + padding ---
            pad = int(self.pad_ratio * max(bw, y2 - y1))
            crop = frame[max(0, y1 - pad):min(h, y2 + pad),
                         max(0, x1 - pad):min(w, x2 + pad)]
            cls_idx = int(boxes.cls[i])
            cls_name = self._class_name(res.names, cls_idx)
            label = f'{cls_name} {score:.2f} err={err_x:+.2f}' + (' OK' if aligned else '')
            if crop.size > 0:
                text = self.decode(crop)
                if text:
                    if text == self.last_text:
                        self.same_count += 1
                    else:
                        self.last_text, self.same_count = text, 1
                    label += f' | {self.last_text}'
                    if self.same_count >= self.confirm_n:
                        # Publish ulang tiap frame agar run BT baru tetap mendapat hasil decode.
                        if text != self.last_pub_text:
                            self.last_pub_text = text
                            self.get_logger().info(f'QR terbaca: {text}')
                        self.pub_res.publish(String(data=text))

            box_color = (0, 255, 0) if aligned else (0, 165, 255)
            cx_px = int(round(cx))
            cy_px = int(round(cy))
            cv2.rectangle(frame, (x1, y1), (x2, y2), box_color, 2)
            cv2.line(frame, (cx_px, y1), (cx_px, y2), (255, 200, 0), 2)
            cv2.circle(frame, (cx_px, cy_px), 4, box_color, -1)
            cv2.line(frame, (target_x_px, cy_px), (cx_px, cy_px), box_color, 2)
            cv2.putText(frame, label, (x1, max(15, y1 - 8)),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.55, box_color, 2)

        status = 'ALIGNED' if aligned else ('TRACKING' if has_det else 'NO QR')
        hud_color = (0, 255, 0) if aligned else ((0, 165, 255) if has_det else (0, 0, 255))
        cv2.putText(frame, f'[QR] {status}', (10, 24),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.6, hud_color, 2)

        self.pub_cmd.publish(cmd)
        self.pub_det.publish(det)
        dbg = self.bridge.cv2_to_imgmsg(frame, 'bgr8')
        dbg.header = msg.header
        self.pub_dbg.publish(dbg)


def main(args=None):
    rclpy.init(args=args)
    node = QRDetector()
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