#!/usr/bin/env python3
"""Perantara attach/detach gripper di simulasi.

attach  : ukur jarak dari mulut capit 2 jari (memperhitungkan sudut tilt
          gripper + pose & quaternion vaquita) ke payload; hanya teruskan ke
          DetachableJoint jika jaraknya <= attach_distance.
detach  : langsung diteruskan ke suction_detach_internal.
"""
import math

import rclpy
from rclpy.node import Node
from rclpy.qos import DurabilityPolicy, QoSProfile
from std_msgs.msg import Bool, Empty, Float64
from tf2_msgs.msg import TFMessage


def _rotate_vec_by_quat(v, q):
    """Rotasi vektor 3D v=(vx,vy,vz) oleh quaternion q=(qx,qy,qz,qw)."""
    vx, vy, vz = v
    qx, qy, qz, qw = q
    norm = math.sqrt(qx * qx + qy * qy + qz * qz + qw * qw)
    if norm < 1e-9:
        return (vx, vy, vz)
    qx, qy, qz, qw = qx / norm, qy / norm, qz / norm, qw / norm
    # t = 2 * cross(q_xyz, v); v' = v + qw * t + cross(q_xyz, t)
    tx = 2.0 * (qy * vz - qz * vy)
    ty = 2.0 * (qz * vx - qx * vz)
    tz = 2.0 * (qx * vy - qy * vx)
    return (
        vx + qw * tx + (qy * tz - qz * ty),
        vy + qw * ty + (qz * tx - qx * tz),
        vz + qw * tz + (qx * ty - qy * tx),
    )


def _clamp(val: float, lo: float, hi: float) -> float:
    return max(lo, min(hi, val))


class SimSuctionManager(Node):
    def __init__(self):
        super().__init__('sim_suction_manager')

        self.declare_parameter('vehicle_pose_topic', '/model/vaquita/pose')
        self.declare_parameter('payload_pose_topic', '/model/payload/pose')
        self.declare_parameter('attach_topic', '/model/vaquita/suction_attach')
        self.declare_parameter('detach_topic', '/model/vaquita/suction_detach')
        self.declare_parameter('attach_internal_topic', '/model/vaquita/suction_attach_internal')
        self.declare_parameter('detach_internal_topic', '/model/vaquita/suction_detach_internal')
        self.declare_parameter('attached_topic', '/model/vaquita/gripper_attached')
        self.declare_parameter('gripper_tilt_topic', '/model/vaquita/gripper_tilt_cmd')
        # Jarak maksimum mulut capit -> payload (meter) agar benar-benar masuk penuh ke dalam capit.
        self.declare_parameter('attach_distance', 0.09)
        self.declare_parameter('check_distance', True)
        # Pivot servo tilt gripper di base_link & jarak mulut capit dari pivot.
        self.declare_parameter('tilt_pivot_xyz', [0.3154, 0.0, -0.1416])
        self.declare_parameter('grip_local_x', 0.058)
        # urutan prioritas nama frame di pesan TF (kalau tidak ada, pakai yang pertama)
        self.declare_parameter('vehicle_frames', ['vaquita', 'base_link'])
        self.declare_parameter('payload_frames', ['payload_link', 'payload'])

        p = self.get_parameter
        self.attach_distance = float(p('attach_distance').value)
        self.check_distance = bool(p('check_distance').value)
        self.tilt_pivot_xyz = tuple(float(x) for x in p('tilt_pivot_xyz').value)
        self.grip_local_x = float(p('grip_local_x').value)
        self.vehicle_frames = list(p('vehicle_frames').value)
        self.payload_frames = list(p('payload_frames').value)

        self._vehicle = None  # (pos_tuple, quat_tuple)
        self._payload = None  # (pos_tuple, quat_tuple)
        self._tilt_angle = 0.0
        self._attached = False
        self._logged_frames = set()

        self.create_subscription(TFMessage, p('vehicle_pose_topic').value,
                                 self._vehicle_cb, 10)
        self.create_subscription(TFMessage, p('payload_pose_topic').value,
                                 self._payload_cb, 10)
        self.create_subscription(Float64, p('gripper_tilt_topic').value,
                                 self._tilt_cb, 10)
        self.create_subscription(Empty, p('attach_topic').value, self._attach_cb, 10)
        self.create_subscription(Empty, p('detach_topic').value, self._detach_cb, 10)

        self._attach_pub = self.create_publisher(Empty, p('attach_internal_topic').value, 10)
        self._detach_pub = self.create_publisher(Empty, p('detach_internal_topic').value, 10)
        attached_qos = QoSProfile(depth=1)
        attached_qos.durability = DurabilityPolicy.TRANSIENT_LOCAL
        self._attached_pub = self.create_publisher(
            Bool, p('attached_topic').value, attached_qos)
        self._attached_pub.publish(Bool(data=False))

        # Retry detach di awal karena DetachableJoint gz-sim 8 auto-attach saat load.
        self._initial_detach_remaining = 20
        self._initial_detach_timer = self.create_timer(0.2, self._initial_detach_cb)

        self.get_logger().info(
            f'Siap. attach_distance={self.attach_distance:.3f} m, '
            f'tilt_pivot={self.tilt_pivot_xyz}, grip_local_x={self.grip_local_x:.3f}, '
            f'check_distance={self.check_distance}')

    def _stop_initial_detach(self):
        if self._initial_detach_timer is not None:
            self._initial_detach_timer.cancel()
            self.destroy_timer(self._initial_detach_timer)
            self._initial_detach_timer = None

    def _initial_detach_cb(self):
        if self._initial_detach_remaining <= 0:
            self._stop_initial_detach()
            return
        if self._initial_detach_remaining == 20:
            self.get_logger().info('Mengirim initial detach untuk melepas auto-attach awal.')
        self._detach_pub.publish(Empty())
        # Baru hitung mundur setelah pose vehicle & payload diterima agar spawn lambat tidak kelewatan.
        if self._vehicle is not None and self._payload is not None:
            self._initial_detach_remaining -= 1
            if self._initial_detach_remaining <= 0:
                self._stop_initial_detach()

    # ---------- pose & tilt ----------
    def _tilt_cb(self, msg: Float64):
        self._tilt_angle = _clamp(float(msg.data), -1.5708, 0.7854)

    def _pick(self, msg: TFMessage, preferred, tag):
        if not msg.transforms:
            return None
        names = [t.child_frame_id for t in msg.transforms]
        if tag not in self._logged_frames:
            self._logged_frames.add(tag)
            self.get_logger().info(f'Frame di pose {tag}: {names}')
        chosen = msg.transforms[0]
        for want in preferred:
            for t in msg.transforms:
                if t.child_frame_id == want or t.child_frame_id.endswith('::' + want):
                    chosen = t
                    break
            else:
                continue
            break
        tr = chosen.transform.translation
        rot = chosen.transform.rotation
        return ((tr.x, tr.y, tr.z), (rot.x, rot.y, rot.z, rot.w))

    def _vehicle_cb(self, msg):
        pose = self._pick(msg, self.vehicle_frames, 'vehicle')
        if pose is not None:
            self._vehicle = pose

    def _payload_cb(self, msg):
        pose = self._pick(msg, self.payload_frames, 'payload')
        if pose is not None:
            self._payload = pose

    def _grip_world_pos(self):
        v_pos, v_quat = self._vehicle
        px, py, pz = self.tilt_pivot_xyz
        local_grip = (
            px + self.grip_local_x * math.cos(self._tilt_angle),
            py,
            pz + self.grip_local_x * math.sin(self._tilt_angle),
        )
        rx, ry, rz = _rotate_vec_by_quat(local_grip, v_quat)
        return (v_pos[0] + rx, v_pos[1] + ry, v_pos[2] + rz)

    # ---------- perintah ----------
    def _attach_cb(self, _msg):
        self._stop_initial_detach()
        # Baca ulang parameter agar perubahan via `ros2 param set` langsung berlaku.
        self.attach_distance = float(self.get_parameter('attach_distance').value)
        self.check_distance = bool(self.get_parameter('check_distance').value)
        self.tilt_pivot_xyz = tuple(
            float(x) for x in self.get_parameter('tilt_pivot_xyz').value)
        self.grip_local_x = float(self.get_parameter('grip_local_x').value)
        if self._attached:
            self.get_logger().info('Sudah menempel, abaikan.')
            return
        if self.check_distance:
            if self._vehicle is None or self._payload is None:
                self.get_logger().warn('Pose vehicle/payload belum diterima, attach ditolak.')
                return
            grip_world = self._grip_world_pos()
            payload_pos = self._payload[0]
            dist = math.dist(grip_world, payload_pos)
            if dist > self.attach_distance:
                self.get_logger().warn(
                    f'Payload terlalu jauh dari mulut capit '
                    f'({dist:.3f} m > {self.attach_distance:.3f} m). Dekatkan capit ke payload.')
                return
            self.get_logger().info(
                f'Jarak mulut capit ke payload {dist:.3f} m <= {self.attach_distance:.3f} m, attach.')
        self._attach_pub.publish(Empty())
        self._attached = True
        self._attached_pub.publish(Bool(data=True))

    def _detach_cb(self, _msg):
        self._detach_pub.publish(Empty())
        if self._attached:
            self.get_logger().info('Detach.')
        self._attached = False
        self._attached_pub.publish(Bool(data=False))


def main(args=None):
    rclpy.init(args=args)
    node = SimSuctionManager()
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        rclpy.shutdown()


if __name__ == '__main__':
    main()
