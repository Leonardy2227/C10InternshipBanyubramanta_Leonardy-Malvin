#!/usr/bin/env python3
"""Jembatan /joy ke MAVROS (/mavros/rc/override, arming, set_mode) untuk mode MANUAL & AUTONOMOUS."""
import math
import subprocess
import time
from typing import Optional

import rclpy
from rclpy.node import Node
from rclpy.qos import DurabilityPolicy, QoSProfile, ReliabilityPolicy
from std_msgs.msg import Empty, Float64, String
from sensor_msgs.msg import Joy
from geometry_msgs.msg import Twist
from mavros_msgs.msg import OverrideRCIn, State
from mavros_msgs.srv import CommandBool, SetMode


def _clamp(val: float, lo: float, hi: float) -> float:
    return max(lo, min(hi, val))


def _quat_from_rpy(roll: float, pitch: float, yaw: float):
    """Konversi RPY (radian) ke quaternion (x, y, z, w)."""
    cr, sr = math.cos(roll / 2.0), math.sin(roll / 2.0)
    cp, sp = math.cos(pitch / 2.0), math.sin(pitch / 2.0)
    cy, sy = math.cos(yaw / 2.0), math.sin(yaw / 2.0)
    return (
        sr * cp * cy - cr * sp * sy,
        cr * sp * cy + sr * cp * sy,
        cr * cp * sy - sr * sp * cy,
        cr * cp * cy + sr * sp * sy,
    )


class JoyToMavros(Node):
    """Menerjemahkan input /joy menjadi OverrideRCIn serta service arm & mode."""

    def __init__(self):
        super().__init__('joy_to_mavros')

        # Rentang PWM dan deadzone
        self.declare_parameter('pwm_min', 1100)
        self.declare_parameter('pwm_max', 1900)
        self.declare_parameter('pwm_neutral', 1500)
        self.declare_parameter('deadzone', 0.08)
        self.declare_parameter('publish_rate', 20.0)
        self.declare_parameter('joy_timeout', 1.0)

        # Pemetaan axis joystick (default: controller Xbox/Logitech standar di joy_node)
        self.declare_parameter('axis_forward', 1)   # Left stick Y
        self.declare_parameter('axis_lateral', 0)   # Left stick X
        self.declare_parameter('axis_throttle', 4)  # Right stick Y
        self.declare_parameter('axis_yaw', 3)       # Right stick X
        self.declare_parameter('axis_pitch', -1)
        self.declare_parameter('axis_roll', -1)

        self.declare_parameter('invert_forward', False)
        self.declare_parameter('invert_lateral', True)
        self.declare_parameter('invert_throttle', False)
        self.declare_parameter('invert_yaw', True)
        self.declare_parameter('invert_pitch', False)
        self.declare_parameter('invert_roll', False)

        # Pemetaan tombol (Start=Arm, Back=Disarm, A=MANUAL/keluar AUTO, B=STABILIZE, X=ALT_HOLD)
        self.declare_parameter('btn_arm', 7)
        self.declare_parameter('btn_disarm', 6)
        self.declare_parameter('btn_mode_manual', 0)
        self.declare_parameter('btn_mode_stabilize', 1)
        self.declare_parameter('btn_mode_depth_hold', 2)

        # Kontrol gripper capit 2 jari (/model/vaquita/servo_cmd) & tilt atas-bawah (/model/vaquita/gripper_tilt_cmd)
        self.declare_parameter('servo_topic', '/model/vaquita/servo_cmd')
        self.declare_parameter('gripper_tilt_topic', '/model/vaquita/gripper_tilt_cmd')
        self.declare_parameter('attach_topic', '/model/vaquita/suction_attach')
        self.declare_parameter('detach_topic', '/model/vaquita/suction_detach')
        # Lepas payload sisa run sebelumnya sebelum reset pose AUTO.
        self.declare_parameter('detach_on_auto_reset', True)
        self.declare_parameter('servo_min', -0.32)
        self.declare_parameter('servo_max', 0.55)
        self.declare_parameter('servo_speed', 0.8)  # rad/s
        self.declare_parameter('gripper_open_angle', 0.50)
        self.declare_parameter('gripper_close_angle', -0.28)
        self.declare_parameter('tilt_min', -1.5708)   # nunduk 90 deg ke bawah
        self.declare_parameter('tilt_max', 0.7854)    # dongak 45 deg ke atas
        self.declare_parameter('tilt_speed', 1.2)     # rad/s saat RB/LB ditahan
        self.declare_parameter('tilt_center', 0.0)    # lurus depan
        self.declare_parameter('btn_servo_up', 5)     # RB (tilt gripper naik)
        self.declare_parameter('btn_servo_down', 4)   # LB (tilt gripper turun)
        self.declare_parameter('btn_servo_center', 3) # Y (reset tilt lurus depan)
        self.declare_parameter('axis_dpad_y', 7)      # D-pad Up=tutup+attach, Down=detach+buka

        # Slow mode: D-pad kanan = toggle ON/OFF, semua kanal gerak * slow_scale
        self.declare_parameter('slow_scale', 0.3)
        self.declare_parameter('axis_dpad_x', 6)      # D-pad left/right pada Xbox 360
        self.declare_parameter('dpad_threshold', 0.5)
        self.declare_parameter('dpad_right_sign', 1)  # +1 kalau kanan = nilai positif

        # Trigger AUTO: Xbox 360 LT (axis 2) / RT (axis 5), +1 lepas -> -1 ditekan.
        self.declare_parameter('axis_lt', 2)          # Xbox 360 LT
        self.declare_parameter('axis_rt', 5)          # Xbox 360 RT
        self.declare_parameter('rt_threshold', -0.5)  # trigger saat axis <= ambang
        # Tombol keluar AUTO tambahan (-1 = nonaktif; keluar utama memakai btn_mode_manual/A).
        self.declare_parameter('btn_exit', -1)
        self.declare_parameter('settle_time', 3.0)    # detik tunggu setelah set_pose
        self.declare_parameter('auto_flight_mode', 'ALT_HOLD')
        self.declare_parameter('mavros_state_topic', '/mavros/state')
        self.declare_parameter('mode_topic', '/mode')
        self.declare_parameter('bt_cmd_vel_topic', '/bt/cmd_vel')
        self.declare_parameter('bt_cmd_vel_timeout', 0.5)  # detik
        # Kalibrasi arah gerak khusus AUTO (terpisah dari invert_* joystick).
        self.declare_parameter('bt_invert_surge', False)
        self.declare_parameter('bt_invert_sway', False)
        self.declare_parameter('bt_invert_heave', False)
        self.declare_parameter('bt_invert_yaw', False)
        self.declare_parameter('gz_bin', 'gz')
        self.declare_parameter('gz_world', 'kolam')
        self.declare_parameter('gz_model', 'vaquita')
        self.declare_parameter('set_pose_timeout', 5.0)
        self.declare_parameter('initial_x', 0.0)
        self.declare_parameter('initial_y', 0.0)
        self.declare_parameter('initial_z', -0.2)
        self.declare_parameter('initial_roll', 0.0)
        self.declare_parameter('initial_pitch', 0.0)
        self.declare_parameter('initial_yaw', 0.0)

        p = self.get_parameter
        self.pwm_min = int(p('pwm_min').value)
        self.pwm_max = int(p('pwm_max').value)
        self.pwm_neutral = int(p('pwm_neutral').value)
        self.deadzone = float(p('deadzone').value)
        self.joy_timeout = float(p('joy_timeout').value)

        self.axis_map = {
            'pitch':    (int(p('axis_pitch').value),    bool(p('invert_pitch').value)),
            'roll':     (int(p('axis_roll').value),     bool(p('invert_roll').value)),
            'throttle': (int(p('axis_throttle').value), bool(p('invert_throttle').value)),
            'yaw':      (int(p('axis_yaw').value),      bool(p('invert_yaw').value)),
            'forward':  (int(p('axis_forward').value),  bool(p('invert_forward').value)),
            'lateral':  (int(p('axis_lateral').value),  bool(p('invert_lateral').value)),
        }

        self.btn_arm = int(p('btn_arm').value)
        self.btn_disarm = int(p('btn_disarm').value)
        self.btn_mode_manual = int(p('btn_mode_manual').value)
        self.btn_mode_stabilize = int(p('btn_mode_stabilize').value)
        self.btn_mode_depth_hold = int(p('btn_mode_depth_hold').value)
        self.mode_buttons = {
            self.btn_mode_manual: 'MANUAL',
            self.btn_mode_stabilize: 'STABILIZE',
            self.btn_mode_depth_hold: 'ALT_HOLD',
        }

        self.servo_min = float(p('servo_min').value)
        self.servo_max = float(p('servo_max').value)
        self.servo_speed = float(p('servo_speed').value)
        self.gripper_open_angle = _clamp(
            float(p('gripper_open_angle').value), self.servo_min, self.servo_max)
        self.gripper_close_angle = _clamp(
            float(p('gripper_close_angle').value), self.servo_min, self.servo_max)
        self.tilt_min = float(p('tilt_min').value)
        self.tilt_max = float(p('tilt_max').value)
        self.tilt_speed = float(p('tilt_speed').value)
        self.tilt_center = _clamp(
            float(p('tilt_center').value), self.tilt_min, self.tilt_max)
        self.btn_servo_up = int(p('btn_servo_up').value)
        self.btn_servo_down = int(p('btn_servo_down').value)
        self.btn_servo_center = int(p('btn_servo_center').value)
        self.axis_dpad_y = int(p('axis_dpad_y').value)

        self.slow_scale = float(p('slow_scale').value)
        self.axis_dpad_x = int(p('axis_dpad_x').value)
        self.dpad_threshold = float(p('dpad_threshold').value)
        self.dpad_right_sign = float(p('dpad_right_sign').value)

        self.axis_lt = int(p('axis_lt').value)
        self.axis_rt = int(p('axis_rt').value)
        self.rt_threshold = float(p('rt_threshold').value)
        self.btn_exit = int(p('btn_exit').value)
        self.settle_time = float(p('settle_time').value)
        self.auto_flight_mode = str(p('auto_flight_mode').value).strip()
        self.bt_cmd_vel_timeout = float(p('bt_cmd_vel_timeout').value)
        self.bt_invert_surge = bool(p('bt_invert_surge').value)
        self.bt_invert_sway = bool(p('bt_invert_sway').value)
        self.bt_invert_heave = bool(p('bt_invert_heave').value)
        self.bt_invert_yaw = bool(p('bt_invert_yaw').value)
        self.detach_on_auto_reset = bool(p('detach_on_auto_reset').value)
        self.gz_bin = str(p('gz_bin').value)
        self.gz_world = str(p('gz_world').value)
        self.gz_model = str(p('gz_model').value)
        self.set_pose_timeout = float(p('set_pose_timeout').value)
        self.initial_pose = (
            float(p('initial_x').value), float(p('initial_y').value),
            float(p('initial_z').value), float(p('initial_roll').value),
            float(p('initial_pitch').value), float(p('initial_yaw').value),
        )

        self._last_joy: Optional[Joy] = None
        self._last_joy_time = self.get_clock().now()
        self._prev_buttons: list[int] = []
        self._prev_dpad_y: float = 0.0
        self._prev_dpad_right: bool = False
        self._prev_lt: float = 1.0
        self._prev_rt: float = 1.0
        self._servo_angle: float = self.gripper_open_angle
        self._tilt_angle: float = self.tilt_center
        self._publish_rate = float(p('publish_rate').value)
        self._last_bt_twist: Optional[Twist] = None
        self._last_bt_time: Optional[float] = None
        self._fcu_state_received = False
        self._fcu_armed = False
        self._fcu_connected = False
        self._fcu_mode = ''

        # State machine teleop
        self.mode = 'MANUAL'
        self.slow_mode = False
        self._reset_epoch = 0
        self._reset_state = 'IDLE'
        self._set_pose_proc = None
        self._set_pose_deadline = None
        self._settle_deadline = None
        self._reset_wait_until = None
        self._reset_wait_logged = False
        self._reset_hard_deadline = None

        self._rc_pub = self.create_publisher(OverrideRCIn, '/mavros/rc/override', 10)
        self._servo_pub = self.create_publisher(Float64, p('servo_topic').value, 10)
        self._tilt_pub = self.create_publisher(Float64, p('gripper_tilt_topic').value, 10)
        self._attach_pub = self.create_publisher(Empty, p('attach_topic').value, 10)
        self._detach_pub = self.create_publisher(Empty, p('detach_topic').value, 10)
        mode_qos = QoSProfile(depth=1)
        mode_qos.durability = DurabilityPolicy.TRANSIENT_LOCAL
        self._mode_pub = self.create_publisher(String, p('mode_topic').value, mode_qos)
        self.create_subscription(Joy, '/joy', self._joy_cb, 10)
        self.create_subscription(
            Twist, p('bt_cmd_vel_topic').value, self._bt_cmd_vel_cb, 10)
        state_qos = QoSProfile(depth=10)
        state_qos.reliability = ReliabilityPolicy.RELIABLE
        state_qos.durability = DurabilityPolicy.TRANSIENT_LOCAL
        self.create_subscription(
            State, p('mavros_state_topic').value, self._state_cb, state_qos)
        self.create_subscription(
            Float64, p('servo_topic').value, self._servo_cmd_cb, 10)
        self.create_subscription(
            Float64, p('gripper_tilt_topic').value, self._tilt_cmd_cb, 10)

        self._arm_cli = self.create_client(CommandBool, '/mavros/cmd/arming')
        self._mode_cli = self.create_client(SetMode, '/mavros/set_mode')

        self.create_timer(1.0 / max(self._publish_rate, 1.0), self._publish_rc_cb)
        self.create_timer(0.1, self._reset_tick)

        self._publish_mode()
        self.get_logger().info('>>> MODE: MANUAL')
        self.get_logger().info(
            'joy_to_mavros siap. Menunggu /joy '
            f'(Arm=btn {self.btn_arm}, Disarm=btn {self.btn_disarm}, '
            f'Tilt LB/RB/Y={self.btn_servo_down}/{self.btn_servo_up}/{self.btn_servo_center}, '
            f'Capit=D-pad Atas/Bawah).'
        )
        self.get_logger().info(
            f'AUTO = LT (axis {self.axis_lt}) atau RT (axis {self.axis_rt}), '
            f'trigger <= {self.rt_threshold}. '
            f'KELUAR AUTO / MANUAL = btn {self.btn_mode_manual} (A).'
        )
        extra_exit = (f' Tombol keluar tambahan = btn {self.btn_exit}.'
                      if self.btn_exit >= 0 else '')
        self.get_logger().info(
            f'B={self.mode_buttons.get(self.btn_mode_stabilize, "-")} dan '
            f'X={self.mode_buttons.get(self.btn_mode_depth_hold, "-")} hanya '
            f'berlaku di MANUAL (mode terbang ArduSub).{extra_exit} '
            f'Slow toggle = D-pad kanan (axis {self.axis_dpad_x}, '
            f'scale {self.slow_scale}); reset world/model = '
            f'{self.gz_world}/{self.gz_model}.'
        )

    # ------------------------------------------------------------------
    # Konversi input
    def _value_to_pwm(self, val: float, invert: bool = False) -> int:
        if invert:
            val = -val
        if abs(val) < self.deadzone:
            return self.pwm_neutral
        if self.slow_mode:
            val *= self.slow_scale
        val = _clamp(val, -1.0, 1.0)
        if val >= 0.0:
            pwm = self.pwm_neutral + val * (self.pwm_max - self.pwm_neutral)
        else:
            pwm = self.pwm_neutral + val * (self.pwm_neutral - self.pwm_min)
        return int(round(_clamp(pwm, self.pwm_min, self.pwm_max)))

    def _axis_to_pwm(self, axes: list[float], idx: int, invert: bool) -> int:
        if idx < 0 or idx >= len(axes):
            return self.pwm_neutral
        return self._value_to_pwm(float(axes[idx]), invert)

    def _is_rising_edge(self, buttons: list[int], idx: int) -> bool:
        if idx < 0 or idx >= len(buttons):
            return False
        prev = self._prev_buttons[idx] if idx < len(self._prev_buttons) else 0
        return prev == 0 and buttons[idx] == 1

    # ------------------------------------------------------------------
    # Callback joystick
    def _joy_cb(self, msg: Joy):
        self._last_joy = msg
        self._last_joy_time = self.get_clock().now()

        axes = list(msg.axes)
        buttons = list(msg.buttons)

        # Tombol MANUAL (A) keluar AUTO atau sinkronkan mode terbang ke MANUAL.
        manual_edge = self._is_rising_edge(buttons, self.btn_mode_manual)
        exit_edge = manual_edge
        if self.btn_exit >= 0 and self.btn_exit != self.btn_mode_manual:
            exit_edge = exit_edge or self._is_rising_edge(buttons, self.btn_exit)

        self._handle_slow_toggle(axes)
        self._handle_mode_trigger(buttons, axes, exit_edge)

        # Tombol arm & mode terbang hanya aktif di MANUAL.
        if self.mode == 'MANUAL':
            if self._is_rising_edge(buttons, self.btn_arm):
                self._call_arm(True)
            elif self._is_rising_edge(buttons, self.btn_disarm):
                self._call_arm(False)

            if exit_edge:
                self._call_set_mode('MANUAL')
            else:
                for btn_idx, mode in self.mode_buttons.items():
                    if btn_idx == self.btn_mode_manual:
                        continue
                    if self._is_rising_edge(buttons, btn_idx):
                        self._call_set_mode(mode)
        else:
            for btn_idx in self.mode_buttons:
                if btn_idx == self.btn_mode_manual:
                    continue
                if self._is_rising_edge(buttons, btn_idx):
                    self.get_logger().info(
                        f'Mode AUTONOMOUS aktif. Tekan tombol MANUAL '
                        f'(btn {self.btn_mode_manual}/A) untuk kembali ke MANUAL.')
                    break

        if self.mode == 'MANUAL' and self._is_rising_edge(buttons, self.btn_servo_center):
            self._tilt_angle = self.tilt_center
            self._tilt_pub.publish(Float64(data=self._tilt_angle))
            self.get_logger().info(
                f'Tilt gripper reset ke {self._tilt_angle:.2f} rad (lurus depan).')

        if 0 <= self.axis_dpad_y < len(msg.axes):
            dpad_y = float(msg.axes[self.axis_dpad_y])
            if self.mode == 'MANUAL':
                if self._prev_dpad_y <= 0.5 and dpad_y > 0.5:
                    self._servo_angle = self.gripper_close_angle
                    self._servo_pub.publish(Float64(data=self._servo_angle))
                    self._attach_pub.publish(Empty())
                    self.get_logger().info('Gripper TUTUP + ATTACH dikirim.')
                elif self._prev_dpad_y >= -0.5 and dpad_y < -0.5:
                    self._detach_pub.publish(Empty())
                    self._servo_angle = self.gripper_open_angle
                    self._servo_pub.publish(Float64(data=self._servo_angle))
                    self.get_logger().info('Gripper BUKA + DETACH dikirim.')
            self._prev_dpad_y = dpad_y

        self._prev_buttons = buttons

    def _handle_slow_toggle(self, axes: list[float]):
        if not (0 <= self.axis_dpad_x < len(axes)):
            return
        val = float(axes[self.axis_dpad_x]) * self.dpad_right_sign
        pressed = val > self.dpad_threshold
        if pressed and not self._prev_dpad_right:
            self.slow_mode = not self.slow_mode
            state = 'ON' if self.slow_mode else 'OFF'
            self.get_logger().info(
                f'>>> SLOW MODE: {state} (scale={self.slow_scale})')
        self._prev_dpad_right = pressed

    def _handle_mode_trigger(self, buttons: list[int], axes: list[float],
                             exit_edge: bool):
        # Keluar AUTO: tombol MANUAL (default A, edge), langsung ke MANUAL.
        if exit_edge and self.mode == 'AUTONOMOUS':
            self._exit_auto()

        # Masuk AUTO saat LT atau RT melewati ambang (edge trigger).
        pressed = False
        if 0 <= self.axis_lt < len(axes):
            lt = float(axes[self.axis_lt])
            lt_pressed = lt <= self.rt_threshold
            was_lt = self._prev_lt <= self.rt_threshold
            pressed = pressed or (lt_pressed and not was_lt)
            self._prev_lt = lt
        if 0 <= self.axis_rt < len(axes):
            rt = float(axes[self.axis_rt])
            rt_pressed = rt <= self.rt_threshold
            was_rt = self._prev_rt <= self.rt_threshold
            pressed = pressed or (rt_pressed and not was_rt)
            self._prev_rt = rt
        if pressed and not exit_edge and self.mode == 'MANUAL':
            self._enter_auto()

    # ------------------------------------------------------------------
    # Publish RC
    def _publish_rc_cb(self):
        msg = OverrideRCIn()
        msg.channels = [OverrideRCIn.CHAN_NOCHANGE] * 18

        elapsed = (self.get_clock().now() - self._last_joy_time).nanoseconds * 1e-9
        if self.mode == 'AUTONOMOUS':
            # Satu sumber: di AUTO hanya _auto_channels() yang bicara.
            for ch, pwm in enumerate(self._auto_channels()):
                msg.channels[ch] = int(pwm)
        elif self._last_joy is None or elapsed > self.joy_timeout:
            # Failsafe: netralkan kanal gerak jika joystick belum/berhenti mengirim
            for ch in range(6):
                msg.channels[ch] = self.pwm_neutral
        else:
            axes = list(self._last_joy.axes)
            order = ('pitch', 'roll', 'throttle', 'yaw', 'forward', 'lateral')
            for ch, key in enumerate(order):
                idx, inv = self.axis_map[key]
                msg.channels[ch] = self._axis_to_pwm(axes, idx, inv)

        self._rc_pub.publish(msg)

        if self.mode == 'MANUAL' and self._last_joy is not None and elapsed <= self.joy_timeout:
            buttons = self._last_joy.buttons
            dt = 1.0 / max(self._publish_rate, 1.0)
            up = 0 <= self.btn_servo_up < len(buttons) and buttons[self.btn_servo_up] == 1
            down = 0 <= self.btn_servo_down < len(buttons) and buttons[self.btn_servo_down] == 1
            if up != down:
                delta = self.tilt_speed * dt * (1.0 if up else -1.0)
                self._tilt_angle = _clamp(self._tilt_angle + delta, self.tilt_min, self.tilt_max)
                self._tilt_pub.publish(Float64(data=self._tilt_angle))

    def _state_cb(self, msg: State):
        self._fcu_state_received = True
        self._fcu_armed = bool(msg.armed)
        self._fcu_connected = bool(msg.connected)
        self._fcu_mode = str(msg.mode)

    def _servo_cmd_cb(self, msg: Float64):
        self._servo_angle = _clamp(float(msg.data), self.servo_min, self.servo_max)

    def _tilt_cmd_cb(self, msg: Float64):
        self._tilt_angle = _clamp(float(msg.data), self.tilt_min, self.tilt_max)

    def _bt_cmd_vel_cb(self, msg: Twist):
        self._last_bt_twist = msg
        self._last_bt_time = time.monotonic()

    def _bt_value_to_pwm(self, val: float, invert: bool) -> int:
        """Map a normalised BT command to PWM, tanpa deadzone/slow mode."""
        val = _clamp(float(val), -1.0, 1.0)
        if invert:
            val = -val
        if abs(val) < 1e-3:
            return self.pwm_neutral
        if val >= 0.0:
            pwm = self.pwm_neutral + val * (self.pwm_max - self.pwm_neutral)
        else:
            pwm = self.pwm_neutral + val * (self.pwm_neutral - self.pwm_min)
        return int(round(_clamp(pwm, self.pwm_min, self.pwm_max)))

    def _auto_channels(self):
        """Petakan /bt/cmd_vel [surge, sway, heave, yaw] ke 6 kanal RC saat AUTO."""
        neutral = [self.pwm_neutral] * 6
        if self._last_bt_twist is None or self._last_bt_time is None:
            return neutral
        if (time.monotonic() - self._last_bt_time) > self.bt_cmd_vel_timeout:
            return neutral

        tw = self._last_bt_twist
        channels = neutral
        channels[2] = self._bt_value_to_pwm(tw.linear.z, self.bt_invert_heave)
        channels[3] = self._bt_value_to_pwm(tw.angular.z, self.bt_invert_yaw)
        channels[4] = self._bt_value_to_pwm(tw.linear.x, self.bt_invert_surge)
        channels[5] = self._bt_value_to_pwm(tw.linear.y, self.bt_invert_sway)
        return channels

    # ------------------------------------------------------------------
    # State machine MANUAL <-> AUTONOMOUS
    def _publish_mode(self):
        self._mode_pub.publish(String(data=self.mode))

    def _publish_neutral_rc(self):
        msg = OverrideRCIn()
        msg.channels = [OverrideRCIn.CHAN_NOCHANGE] * 18
        for ch in range(6):
            msg.channels[ch] = self.pwm_neutral
        self._rc_pub.publish(msg)

    def _enter_auto(self):
        if self.mode == 'AUTONOMOUS':
            return
        self.mode = 'AUTONOMOUS'
        self._reset_epoch += 1
        epoch = self._reset_epoch
        self._reset_state = 'IDLE'
        self._last_bt_twist = None
        self._last_bt_time = None
        self._reset_wait_until = None
        self._reset_wait_logged = False
        self._reset_hard_deadline = time.monotonic() + 25.0
        # Publish /mode ditunda sampai reset pose & arm selesai agar BT tidak jalan dari pose lama.
        self.get_logger().info(
            '>>> MODE: AUTONOMOUS (reset pose dulu; BT menunggu reset selesai)')

        # 0/5 DETACH, BUKA CAPIT, & RESET TILT: pastikan payload dari run sebelumnya
        # tidak ikut ter-reset dan menutupi kamera bawah.
        if self.detach_on_auto_reset:
            self._detach_pub.publish(Empty())
            self._servo_angle = self.gripper_open_angle
            self._servo_pub.publish(Float64(data=self._servo_angle))
            self._tilt_angle = self.tilt_center
            self._tilt_pub.publish(Float64(data=self._tilt_angle))
            self.get_logger().info(
                '[RESET 0/5] DETACH + BUKA GRIPPER + RESET TILT: payload lama dilepas sebelum reset pose.')

        # 1/5 STOP
        self._publish_neutral_rc()
        self.get_logger().info('[RESET 1/5] STOP: RC dinetralkan.')

        # 2/5 DISARM
        self._start_disarm(epoch)

    def _exit_auto(self):
        if self.mode != 'AUTONOMOUS':
            return
        self.mode = 'MANUAL'
        self._reset_epoch += 1
        self._cancel_reset()
        self._last_bt_twist = None
        self._last_bt_time = None
        self._publish_mode()
        self._publish_neutral_rc()
        self.get_logger().info('>>> MODE: MANUAL')

    def _start_disarm(self, epoch: int):
        if self._fcu_state_received and not self._fcu_armed:
            self.get_logger().info(
                '[RESET 2/5] DISARM: ROV sudah disarmed, lanjut SET_POSE.')
            self._start_set_pose(epoch)
            return
        if not self._arm_cli.service_is_ready():
            # Coba ulang tiap 0.5 s jika service arming MAVROS belum siap.
            self._reset_state = 'DISARM_WAIT'
            self._reset_wait_until = time.monotonic() + 0.5
            if not self._reset_wait_logged:
                self._reset_wait_logged = True
                self.get_logger().warn(
                    '[RESET 2/5] DISARM: service /mavros/cmd/arming belum siap; '
                    'mencoba lagi (BT belum dijalankan).')
            return
        self._reset_wait_logged = False
        self._reset_state = 'DISARM'
        req = CommandBool.Request()
        req.value = False
        fut = self._arm_cli.call_async(req)
        fut.add_done_callback(lambda f: self._on_reset_disarm(f, epoch))

    def _on_reset_disarm(self, fut, epoch: int):
        if epoch != self._reset_epoch:
            return
        try:
            res = fut.result()
        except Exception as exc:
            if self._fcu_state_received and not self._fcu_armed:
                self.get_logger().info(
                    '[RESET 2/5] DISARM: ROV sudah disarmed, lanjut SET_POSE.')
                self._start_set_pose(epoch)
                return
            self._reset_state = 'DISARM_WAIT'
            self._reset_wait_until = time.monotonic() + 0.5
            self.get_logger().warn(
                f'[RESET 2/5] DISARM gagal memanggil service ({exc}), mencoba lagi...')
            return
        if not res.success:
            if self._fcu_state_received and not self._fcu_armed:
                self.get_logger().info(
                    '[RESET 2/5] DISARM: ROV sudah disarmed, lanjut SET_POSE.')
                self._start_set_pose(epoch)
                return
            self._reset_state = 'DISARM_WAIT'
            self._reset_wait_until = time.monotonic() + 0.5
            self.get_logger().warn(
                f'[RESET 2/5] DISARM ditolak (result={res.result}), mencoba lagi...')
            return
        self.get_logger().info('[RESET 2/5] DISARM: sukses.')
        self._start_set_pose(epoch)

    def _start_set_pose(self, epoch: int):
        self._reset_state = 'SET_POSE'
        x, y, z, roll, pitch, yaw = self.initial_pose
        qx, qy, qz, qw = _quat_from_rpy(roll, pitch, yaw)
        req = (
            f'name: "{self.gz_model}", '
            f'position: {{x: {x}, y: {y}, z: {z}}}, '
            f'orientation: {{x: {qx}, y: {qy}, z: {qz}, w: {qw}}}'
        )
        cmd = [
            self.gz_bin, 'service',
            '-s', f'/world/{self.gz_world}/set_pose',
            '--reqtype', 'gz.msgs.Pose',
            '--reptype', 'gz.msgs.Boolean',
            '--timeout', str(int(self.set_pose_timeout * 1000.0)),
            '--req', req,
        ]
        self.get_logger().info(
            f'[RESET 3/5] SET_POSE: {self.gz_model} -> '
            f'x={x} y={y} z={z} rpy=({roll}, {pitch}, {yaw}) ...')
        try:
            self._set_pose_proc = subprocess.Popen(
                cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        except Exception as exc:
            self.get_logger().error(
                f'[RESET 3/5] SET_POSE: gagal menjalankan {self.gz_bin}: {exc}')
            self._set_pose_proc = None
            self._abort_auto_to_manual(f'SET_POSE tidak bisa dijalankan ({exc})')
            return
        self._set_pose_deadline = time.monotonic() + self.set_pose_timeout + 1.0

    def _reset_tick(self):
        now = time.monotonic()

        if (self._reset_hard_deadline is not None and
                self._reset_state not in ('IDLE', 'DONE', 'ABORTED') and
                now > self._reset_hard_deadline):
            self._abort_auto_to_manual('reset tidak selesai dalam 25 s')
            return

        if self._reset_state == 'DISARM_WAIT':
            if self._reset_wait_until is not None and now >= self._reset_wait_until:
                self._start_disarm(self._reset_epoch)
            return
        if self._reset_state == 'SET_MODE_WAIT':
            if self._reset_wait_until is not None and now >= self._reset_wait_until:
                self._start_set_mode_auto(self._reset_epoch)
            return
        if self._reset_state == 'ARM_WAIT':
            if self._reset_wait_until is not None and now >= self._reset_wait_until:
                self._start_arm(self._reset_epoch)
            return

        if self._reset_state == 'SET_POSE' and self._set_pose_proc is not None:
            rc = self._set_pose_proc.poll()
            if rc is None:
                if self._set_pose_deadline is not None and now > self._set_pose_deadline:
                    self.get_logger().error(
                        '[RESET 3/5] SET_POSE: timeout, proses gz dihentikan.')
                    self._set_pose_proc.kill()
                    self._set_pose_proc = None
                    self._abort_auto_to_manual('SET_POSE timeout')
                return

            out, err = self._set_pose_proc.communicate()
            self._set_pose_proc = None
            text = f'{out or ""}{err or ""}'.strip()
            ok = rc == 0 and 'true' in text.lower() and 'false' not in text.lower()
            if ok:
                self.get_logger().info('[RESET 3/5] SET_POSE: sukses.')
                self._reset_state = 'SETTLE'
                self._settle_deadline = now + self.settle_time
                self.get_logger().info(
                    f'[RESET 4/5] TUNGGU: {self.settle_time:.1f} s sampai stabil ...')
            else:
                self.get_logger().error(
                    f'[RESET 3/5] SET_POSE: gagal (rc={rc}, output={text!r}).')
                self._abort_auto_to_manual('SET_POSE gagal')

        elif self._reset_state == 'SETTLE':
            if self._settle_deadline is not None and now >= self._settle_deadline:
                self.get_logger().info('[RESET 4/5] TUNGGU: selesai.')
                if self.auto_flight_mode:
                    self._start_set_mode_auto(self._reset_epoch)
                else:
                    self._start_arm(self._reset_epoch)

    def _start_set_mode_auto(self, epoch: int):
        if self._fcu_state_received and self._fcu_mode == self.auto_flight_mode:
            self.get_logger().info(
                f'[RESET 4b/5] SET_MODE: sudah di mode {self.auto_flight_mode}, lanjut ARM.')
            self._start_arm(epoch)
            return
        if not self._mode_cli.service_is_ready():
            self._reset_state = 'SET_MODE_WAIT'
            self._reset_wait_until = time.monotonic() + 0.5
            if not self._reset_wait_logged:
                self._reset_wait_logged = True
                self.get_logger().warn(
                    '[RESET 4b/5] SET_MODE: service /mavros/set_mode belum siap; '
                    'mencoba lagi (BT belum dijalankan).')
            return
        self._reset_wait_logged = False
        self._reset_state = 'SET_MODE'
        req = SetMode.Request()
        req.base_mode = 0
        req.custom_mode = self.auto_flight_mode
        fut = self._mode_cli.call_async(req)
        fut.add_done_callback(lambda f: self._on_reset_set_mode(f, epoch))

    def _on_reset_set_mode(self, fut, epoch: int):
        if epoch != self._reset_epoch:
            return
        try:
            res = fut.result()
        except Exception as exc:
            self._reset_state = 'SET_MODE_WAIT'
            self._reset_wait_until = time.monotonic() + 0.5
            self.get_logger().warn(
                f'[RESET 4b/5] SET_MODE gagal memanggil service ({exc}), mencoba lagi...')
            return
        if res.mode_sent or (self._fcu_state_received and self._fcu_mode == self.auto_flight_mode):
            self.get_logger().info(
                f'[RESET 4b/5] SET_MODE: {self.auto_flight_mode} terkirim.')
            self._start_arm(epoch)
        else:
            self._reset_state = 'SET_MODE_WAIT'
            self._reset_wait_until = time.monotonic() + 0.5
            self.get_logger().warn(
                f'[RESET 4b/5] SET_MODE {self.auto_flight_mode} belum diterima, mencoba lagi...')

    def _start_arm(self, epoch: int):
        if not self._arm_cli.service_is_ready():
            self._reset_state = 'ARM_WAIT'
            self._reset_wait_until = time.monotonic() + 0.5
            if not self._reset_wait_logged:
                self._reset_wait_logged = True
                self.get_logger().warn(
                    '[RESET 5/5] ARM: service /mavros/cmd/arming belum siap; '
                    'mencoba lagi (BT belum dijalankan).')
            return
        self._reset_wait_logged = False
        self._reset_state = 'ARM'
        req = CommandBool.Request()
        req.value = True
        fut = self._arm_cli.call_async(req)
        fut.add_done_callback(lambda f: self._on_reset_arm(f, epoch))

    def _on_reset_arm(self, fut, epoch: int):
        if epoch != self._reset_epoch:
            return
        try:
            res = fut.result()
        except Exception as exc:
            self._reset_state = 'ARM_WAIT'
            self._reset_wait_until = time.monotonic() + 0.5
            self.get_logger().warn(
                f'[RESET 5/5] ARM gagal memanggil service ({exc}), mencoba lagi...')
            return
        if res.success:
            self._reset_state = 'DONE'
            self._reset_hard_deadline = None
            # Baru sekarang BT boleh mulai: ROV sudah di pose awal, diam,
            # dan armed.
            self._publish_mode()
            self.get_logger().info(
                '[RESET 5/5] ARM: sukses. AUTO siap; BT boleh mulai.')
        else:
            self._reset_state = 'ARM_WAIT'
            self._reset_wait_until = time.monotonic() + 0.5
            self.get_logger().warn(
                f'[RESET 5/5] ARM ditolak (result={res.result}), mencoba lagi...')

    def _abort_auto_to_manual(self, reason: str):
        """Reset gagal: jangan jalankan BT dari pose lama."""
        self.get_logger().error(
            f'[RESET] GAGAL: {reason}. Kembali ke MANUAL; BT tidak dijalankan.')
        self.mode = 'MANUAL'
        self._reset_epoch += 1
        self._cancel_reset()
        self._reset_state = 'ABORTED'
        self._publish_mode()
        self._publish_neutral_rc()

    def _cancel_reset(self):
        if self._set_pose_proc is not None:
            self._set_pose_proc.kill()
            try:
                self._set_pose_proc.communicate(timeout=1.0)
            except Exception:
                pass
            self._set_pose_proc = None
        if self._reset_state not in ('IDLE', 'DONE', 'ABORTED'):
            self.get_logger().warn(
                f'[RESET] dibatalkan pada tahap {self._reset_state}.')
        self._reset_state = 'IDLE'
        self._set_pose_deadline = None
        self._settle_deadline = None
        self._reset_wait_until = None
        self._reset_wait_logged = False
        self._reset_hard_deadline = None

    # ------------------------------------------------------------------
    # Service MAVROS (dipakai tombol arm/disarm/mode di MANUAL)
    def _call_arm(self, arm: bool):
        if not self._arm_cli.service_is_ready():
            self.get_logger().warn('/mavros/cmd/arming belum siap.')
            return
        req = CommandBool.Request()
        req.value = arm
        fut = self._arm_cli.call_async(req)
        fut.add_done_callback(lambda f: self._on_arm_done(f, arm))

    def _on_arm_done(self, fut, arm: bool):
        try:
            res = fut.result()
            action = 'ARM' if arm else 'DISARM'
            if res.success:
                self.get_logger().info(f'{action} berhasil.')
            else:
                self.get_logger().warn(f'{action} ditolak (result={res.result}).')
        except Exception as exc:
            self.get_logger().error(f'Gagal memanggil arming: {exc}')

    def _call_set_mode(self, mode: str):
        if not self._mode_cli.service_is_ready():
            self.get_logger().warn('/mavros/set_mode belum siap.')
            return
        req = SetMode.Request()
        req.base_mode = 0
        req.custom_mode = mode
        fut = self._mode_cli.call_async(req)
        fut.add_done_callback(lambda f: self._on_mode_done(f, mode))

    def _on_mode_done(self, fut, mode: str):
        try:
            res = fut.result()
            if res.mode_sent:
                self.get_logger().info(f'Set mode {mode} terkirim.')
            else:
                self.get_logger().warn(f'Set mode {mode} gagal dikirim.')
        except Exception as exc:
            self.get_logger().error(f'Gagal memanggil set_mode: {exc}')

    def destroy_node(self):
        self._cancel_reset()
        super().destroy_node()


def main(args=None):
    rclpy.init(args=args)
    node = JoyToMavros()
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
