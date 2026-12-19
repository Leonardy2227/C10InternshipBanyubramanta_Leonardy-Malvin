#!/usr/bin/env python3
"""Node gabungan deteksi QR (kamera bawah) + huruf (kamera depan) — versi lama."""
import rclpy
from rclpy.node import Node
from rclpy.qos import qos_profile_sensor_data
from sensor_msgs.msg import Image
from std_msgs.msg import String
from geometry_msgs.msg import Twist
from cv_bridge import CvBridge
import cv2
from ultralytics import YOLO


class StreamDetector:
    """Satu model YOLO + satu topic kamera + publisher sendiri."""

    def __init__(self, node, prefix, model_path, image_topic, decode_qr=False):
        self.node = node
        self.prefix = prefix
        self.model = YOLO(model_path)
        self.qr = cv2.QRCodeDetector() if decode_qr else None
        self.bridge = CvBridge()

        p = node.get_parameter
        self.conf = p('conf').value
        self.imgsz = p('imgsz').value
        self.pad_ratio = p('pad_ratio').value
        self.stop_ratio = p('stop_width_ratio').value
        self.confirm_n = p('confirm_count').value
        self.k_yaw = p('k_yaw').value
        self.k_fwd = p('k_forward').value

        self.last_text = ''
        self.same_count = 0
        self.done = False

        self.sub = node.create_subscription(
            Image, image_topic, self.on_image, qos_profile_sensor_data)
        self.pub_dbg = node.create_publisher(Image, f'/{prefix}/debug_image', 1)
        self.pub_res = node.create_publisher(String, f'/{prefix}/result', 10)
        self.pub_cmd = node.create_publisher(Twist, f'/{prefix}/cmd_vel', 10)

        node.get_logger().info(
            f'[{prefix}] model: {model_path} | topic: {image_topic}')

    # ------------------------------------------------------------------
    def decode(self, crop):
        """Coba decode QR; kalau gagal, upscale + grayscale + CLAHE."""
        if crop is None or crop.size == 0 or crop.shape[0] < 10 or crop.shape[1] < 10:
            return ''
        try:
            text, _, _ = self.qr.detectAndDecode(crop)
            if text:
                return text
        except cv2.error:
            pass
        try:
            gray = cv2.cvtColor(crop, cv2.COLOR_BGR2GRAY)
            gray = cv2.resize(gray, None, fx=2.0, fy=2.0, interpolation=cv2.INTER_CUBIC)
            gray = cv2.createCLAHE(clipLimit=2.0, tileGridSize=(8, 8)).apply(gray)
            text, _, _ = self.qr.detectAndDecode(gray)
            return text or ''
        except cv2.error:
            return ''

    def read_text(self, frame, res, i, x1, y1, x2, y2):
        """QR -> isi QR hasil decode. Huruf -> nama kelas model."""
        if self.qr is None:
            return str(self.model.names[int(res.boxes.cls[i])])

        h, w = frame.shape[:2]
        bw, bh = x2 - x1, y2 - y1
        pad = int(self.pad_ratio * max(bw, bh))
        crop = frame[max(0, y1 - pad):min(h, y2 + pad),
                     max(0, x1 - pad):min(w, x2 + pad)]
        if crop.size == 0:
            return ''
        return self.decode(crop)

    def on_image(self, msg):
        frame = self.bridge.imgmsg_to_cv2(msg, 'bgr8')
        h, w = frame.shape[:2]

        res = self.model.predict(frame, conf=self.conf, imgsz=self.imgsz, verbose=False)[0]
        boxes = res.boxes

        cmd = Twist()

        if len(boxes) > 0:
            # ambil deteksi dengan confidence tertinggi
            i = int(boxes.conf.argmax())
            x1, y1, x2, y2 = map(int, boxes.xyxy[i].tolist())
            bw = x2 - x1

            # --- saran gerak (visual servoing sederhana) ---
            cx = (x1 + x2) / 2.0
            err_x = (cx - w / 2.0) / (w / 2.0)          # -1 (kiri) .. +1 (kanan)
            width_ratio = bw / float(w)
            if not self.done:
                cmd.angular.z = -self.k_yaw * err_x
                if width_ratio < self.stop_ratio:
                    cmd.linear.x = self.k_fwd

            # --- baca isi QR / nama huruf (hasil hanya di terminal) ---
            label = str(self.model.names[int(boxes.cls[i])])
            if not self.done:
                text = self.read_text(frame, res, i, x1, y1, x2, y2)
                if text:
                    if text == self.last_text:
                        self.same_count += 1
                    else:
                        self.last_text, self.same_count = text, 1
                    if self.same_count >= self.confirm_n:
                        self.done = True
                        self.pub_res.publish(String(data=text))
                        self.node.get_logger().info(f'[{self.prefix}] terbaca: {text}')
                        cmd = Twist()  # stop

            cv2.rectangle(frame, (x1, y1), (x2, y2), (0, 255, 0), 2)
            cv2.putText(frame, label, (x1, max(15, y1 - 8)),
                        cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 0), 2)

        self.pub_cmd.publish(cmd)
        dbg = self.bridge.cv2_to_imgmsg(frame, 'bgr8')
        dbg.header = msg.header
        self.pub_dbg.publish(dbg)


class ROVDetector(Node):
    def __init__(self):
        super().__init__('rov_detector')

        self.declare_parameter(
            'qr_model_path',
            '/home/leonardy/WS-ROS2-MINI-ROV/training/qr_detection/runs/detect/weights/best.pt')
        self.declare_parameter(
            'huruf_model_path',
            '/home/leonardy/WS-ROS2-MINI-ROV/training/huruf_detection/runs/detect/weights/best.pt')
        self.declare_parameter('qr_image_topic', '/bottom_camera/image_raw')
        self.declare_parameter('huruf_image_topic', '/front_camera/image_raw')
        self.declare_parameter('conf', 0.5)
        self.declare_parameter('imgsz', 640)
        self.declare_parameter('pad_ratio', 0.15)        # padding crop QR (quiet zone)
        self.declare_parameter('stop_width_ratio', 0.35)  # berhenti maju jika lebar box >= 35% lebar frame
        self.declare_parameter('confirm_count', 2)        # deteksi harus sama N kali berturut-turut
        self.declare_parameter('k_yaw', 0.8)
        self.declare_parameter('k_forward', 0.3)

        p = self.get_parameter
        self.qr_detector = StreamDetector(
            self, 'qr', p('qr_model_path').value,
            p('qr_image_topic').value, decode_qr=True)
        self.huruf_detector = StreamDetector(
            self, 'huruf', p('huruf_model_path').value,
            p('huruf_image_topic').value, decode_qr=False)


def main(args=None):
    rclpy.init(args=args)
    node = ROVDetector()
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        rclpy.shutdown()


if __name__ == '__main__':
    main()
