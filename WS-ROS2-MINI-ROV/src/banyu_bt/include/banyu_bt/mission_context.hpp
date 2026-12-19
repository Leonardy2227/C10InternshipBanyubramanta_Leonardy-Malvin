#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include <rclcpp/rclcpp.hpp>

#include <geometry_msgs/msg/twist.hpp>
#include <mavros_msgs/srv/set_mode.hpp>
#include <sensor_msgs/msg/imu.hpp>
#include <std_msgs/msg/bool.hpp>
#include <std_msgs/msg/empty.hpp>
#include <std_msgs/msg/float32_multi_array.hpp>
#include <std_msgs/msg/float64.hpp>
#include <std_msgs/msg/string.hpp>
#include <tf2_msgs/msg/tf_message.hpp>

namespace banyu_bt
{

inline double clampCmd(double v, double limit)
{
  return std::max(-limit, std::min(limit, v));
}

// Wrap sudut ke [-pi, pi].
inline double wrapPi(double a)
{
  while (a > M_PI) {
    a -= 2.0 * M_PI;
  }
  while (a < -M_PI) {
    a += 2.0 * M_PI;
  }
  return a;
}

inline double deg2rad(double d) { return d * M_PI / 180.0; }
inline double rad2deg(double r) { return r * 180.0 / M_PI; }

// Hitung perintah gerak sumbu proporsional dengan deadband, min_cmd, dan saturasi.
inline double axisControlCmd(
  double err, double kp, double sign, double deadband, double min_cmd, double max_cmd)
{
  if (kp <= 0.0 || std::fabs(err) <= deadband) {
    return 0.0;
  }
  double cmd = kp * err * sign;
  if (min_cmd > 0.0 && std::fabs(cmd) < min_cmd) {
    cmd = std::copysign(min_cmd, cmd);
  }
  return clampCmd(cmd, max_cmd);
}

// Hitung koreksi yaw untuk mengunci heading ke target_yaw (angular.z > 0 = putar kanan).
inline double yawHoldControlCmd(
  double target_yaw, double current_yaw, double kp, double deadband_rad,
  double min_cmd, double max_cmd)
{
  const double err = wrapPi(target_yaw - current_yaw);
  if (kp <= 0.0 || std::fabs(err) <= deadband_rad) {
    return 0.0;
  }
  double cmd = -kp * err;
  if (min_cmd > 0.0 && std::fabs(cmd) < min_cmd) {
    cmd = std::copysign(min_cmd, cmd);
  }
  return clampCmd(cmd, max_cmd);
}

// Pose planar vehicle di frame dunia Gazebo (m & rad).
struct VehiclePoseXY
{
  double x = 0.0;
  double y = 0.0;
  double yaw = 0.0;
};

// Satu frame deteksi dari /<prefix>/detection: [visible, cx, cy, w, h, img_w, img_h, conf].
struct DetectionFrame
{
  bool visible = false;
  double cx = 0.0;
  double cy = 0.0;
  double w = 0.0;
  double h = 0.0;
  int img_w = 0;
  int img_h = 0;
  double conf = 0.0;

  double errX() const
  {
    return img_w > 0 ? (cx - img_w / 2.0) / (img_w / 2.0) : 0.0;
  }
  double errY() const
  {
    return img_h > 0 ? (cy - img_h / 2.0) / (img_h / 2.0) : 0.0;
  }
  double widthRatio() const
  {
    return img_w > 0 ? w / static_cast<double>(img_w) : 0.0;
  }
  bool touchesEdge(double margin_px) const
  {
    if (!visible) {
      return false;
    }
    return (cx - w / 2.0) <= margin_px || (cx + w / 2.0) >= (img_w - margin_px) ||
           (cy - h / 2.0) <= margin_px || (cy + h / 2.0) >= (img_h - margin_px);
  }
};

// Pelacak deteksi dengan debounce dan watchdog stale data.
struct DetectionTracker
{
  DetectionFrame frame;
  int consec_visible = 0;
  int consec_lost = 0;
  double last_visible_err_x = 0.0;
  double last_visible_err_y = 0.0;
  bool has_last_visible = false;
  bool has_update = false;
  std::chrono::steady_clock::time_point last_update{};

  static constexpr double kStaleTimeoutS = 1.5;

  void update(const DetectionFrame & f)
  {
    frame = f;
    has_update = true;
    last_update = std::chrono::steady_clock::now();
    if (f.visible) {
      ++consec_visible;
      consec_lost = 0;
      last_visible_err_x = f.errX();
      last_visible_err_y = f.errY();
      has_last_visible = true;
    } else {
      consec_visible = 0;
      ++consec_lost;
    }
  }

  bool stale() const
  {
    if (!has_update) {
      return true;
    }
    const double age = std::chrono::duration<double>(
      std::chrono::steady_clock::now() - last_update).count();
    return age > kStaleTimeoutS;
  }

  bool visibleFor(int n) const
  {
    return has_update && !stale() && frame.visible &&
           consec_visible >= std::max(1, n);
  }
  bool lostFor(int n) const
  {
    if (!has_update) {
      return false;
    }
    if (stale()) {
      return true;
    }
    return !frame.visible && consec_lost >= std::max(1, n);
  }
  void reset()
  {
    frame = DetectionFrame{};
    consec_visible = 0;
    consec_lost = 0;
    last_visible_err_x = 0.0;
    last_visible_err_y = 0.0;
    has_last_visible = false;
    has_update = false;
    last_update = std::chrono::steady_clock::time_point{};
  }
};

// Parameter runtime bt_runner (sebagian juga dipush ke blackboard XML).
struct MissionParams
{
  std::string cmd_vel_topic{"/bt/cmd_vel"};
  std::string qr_detection_topic{"/qr/detection"};
  std::string qr_result_topic{"/qr/result"};
  std::string letter_detection_topic{"/letter/detection"};
  std::string pipe_detection_topic{"/pipe/detection"};
  std::string servo_topic{"/model/vaquita/servo_cmd"};
  std::string gripper_tilt_topic{"/model/vaquita/gripper_tilt_cmd"};
  std::string suction_attach_topic{"/model/vaquita/suction_attach"};
  std::string suction_detach_topic{"/model/vaquita/suction_detach"};
  std::string gripper_attached_topic{"/model/vaquita/gripper_attached"};
  std::string set_mode_service{"/mavros/set_mode"};
  std::string imu_topic{"/mavros/imu/data"};
  std::string depth_topic{"/mavros/global_position/rel_alt"};
  std::string vehicle_pose_topic{"/model/vaquita/pose"};
  std::string mode_topic{"/mode"};
  std::string status_topic{"/bt/status"};
  std::string tree_file;
  std::string tree_id{"MisiAuto"};
  std::string servo_backend{"gazebo"};
  std::vector<std::string> mode_auto_values{"AUTO", "AUTONOMOUS"};
  double tick_hz{20.0};
  int groot2_port{1667};
  double auto_start_delay_s{4.0};
  double max_cmd{0.6};

  double servo_safe{0.50};  // gripper terbuka aman (buka=+0.50, tutup=-0.25)

  double qr_surge_sign{-1.0};  // kamera bawah menghadap bawah: image -v (errY<0) = +X_base maju
  double qr_sway_sign{1.0};
  double qr_yaw_sign{1.0};
  double pipe_sway_sign{1.0};
  double pipe_yaw_sign{1.0};

  // Batas depth (rel_alt, negatif = lebih dalam).
  double depth_dock{-0.58};
  double depth_bottom{-0.85};
  double depth_top{-0.05};
  double depth_release{-0.14};
};

// State bersama semua node BT: publisher, subscriber sensor, dan client MAVROS.
class MissionContext
{
public:
  using Ptr = std::shared_ptr<MissionContext>;

  MissionContext(rclcpp::Node * node, const MissionParams & params);

  void publishCmd(double surge, double sway, double heave, double yaw);
  void publishZero();
  void setServo(double angle);
  void setTilt(double angle);
  void attachPayload();
  void detachPayload();
  bool saveDepth();
  bool saveYaw();
  bool isSetModeReady() const;
  rclcpp::Client<mavros_msgs::srv::SetMode>::SharedFuture setFlightModeAsync(
    const std::string & mode);
  void reset();

  rclcpp::Node * node() const { return node_; }
  const MissionParams & params() const { return params_; }

  std::optional<double> yawRad() const { return yaw_; }
  std::optional<double> savedYaw() const { return saved_yaw_; }
  std::optional<double> depth() const { return depth_; }
  std::optional<double> savedDepth() const { return saved_depth_; }
  std::optional<VehiclePoseXY> poseXY() const { return pose_xy_; }
  bool isGripperAttached() const { return gripper_attached_; }

  DetectionTracker qr;
  DetectionTracker letter;
  DetectionTracker pipe;
  std::string qr_text;

private:
  void onDetection(
    const std_msgs::msg::Float32MultiArray::SharedPtr msg, DetectionTracker & tracker);
  void onImu(const sensor_msgs::msg::Imu::SharedPtr msg);
  void onDepth(const std_msgs::msg::Float64::SharedPtr msg);
  void onQrResult(const std_msgs::msg::String::SharedPtr msg);
  void onVehiclePose(const tf2_msgs::msg::TFMessage::SharedPtr msg);

  rclcpp::Node * node_;
  MissionParams params_;

  rclcpp::Publisher<geometry_msgs::msg::Twist>::SharedPtr cmd_pub_;
  rclcpp::Publisher<std_msgs::msg::Float64>::SharedPtr servo_pub_;
  rclcpp::Publisher<std_msgs::msg::Float64>::SharedPtr tilt_pub_;
  rclcpp::Publisher<std_msgs::msg::Empty>::SharedPtr attach_pub_;
  rclcpp::Publisher<std_msgs::msg::Empty>::SharedPtr detach_pub_;
  rclcpp::Client<mavros_msgs::srv::SetMode>::SharedPtr set_mode_cli_;

  rclcpp::Subscription<std_msgs::msg::Float32MultiArray>::SharedPtr qr_det_sub_;
  rclcpp::Subscription<std_msgs::msg::Float32MultiArray>::SharedPtr letter_det_sub_;
  rclcpp::Subscription<std_msgs::msg::Float32MultiArray>::SharedPtr pipe_det_sub_;
  rclcpp::Subscription<std_msgs::msg::String>::SharedPtr qr_result_sub_;
  rclcpp::Subscription<sensor_msgs::msg::Imu>::SharedPtr imu_sub_;
  rclcpp::Subscription<std_msgs::msg::Float64>::SharedPtr depth_sub_;
  rclcpp::Subscription<std_msgs::msg::Bool>::SharedPtr attached_sub_;
  rclcpp::Subscription<tf2_msgs::msg::TFMessage>::SharedPtr vehicle_pose_sub_;

  std::optional<double> yaw_;
  std::optional<double> saved_yaw_;
  std::optional<double> depth_;
  std::optional<double> saved_depth_;
  std::optional<VehiclePoseXY> pose_xy_;
  bool gripper_attached_ = false;
};

// Hitung koreksi sway visual terhadap garis tengah pipa (best-effort: 0 bila pipa tak tampak).
inline double pipeAlignSwayCmd(
  const MissionContext & ctx, double target_x, double kp_sway,
  double deadband, double min_cmd, double max_cmd)
{
  if (!ctx.pipe.visibleFor(1)) {
    return 0.0;
  }
  const double ex = ctx.pipe.frame.errX() - target_x;
  return axisControlCmd(
    ex, kp_sway, ctx.params().pipe_sway_sign, deadband, min_cmd, max_cmd);
}

// Tentukan target depth dari nama limit ('bottom'/'dock'/'top'/'release') atau depth saat ini.
inline std::optional<double> resolveHoldDepthTarget(
  const MissionContext & ctx, const std::string & limit)
{
  if (limit == "bottom") {
    return ctx.params().depth_bottom;
  }
  if (limit == "dock") {
    return ctx.params().depth_dock;
  }
  if (limit == "top") {
    return ctx.params().depth_top;
  }
  if (limit == "release") {
    return ctx.params().depth_release;
  }
  return ctx.depth();
}

// Hitung koreksi heave tertutup untuk menahan kedalaman di target_depth (rel_alt, negatif = lebih dalam).
inline double depthHoldControlCmd(
  const MissionContext & ctx, double target_depth, double kp,
  double deadband_m, double min_cmd, double max_cmd, bool no_up = false)
{
  const auto d = ctx.depth();
  if (!d.has_value()) {
    return 0.0;
  }
  // err < 0 berarti ROV lebih dangkal (naik di atas target) -> butuh heave negatif (turun).
  const double err = target_depth - *d;
  if (no_up && err >= -deadband_m) {
    return 0.0;
  }
  const double cmd = axisControlCmd(err, kp, 1.0, deadband_m, min_cmd, max_cmd);
  if (no_up && cmd > 0.0) {
    return 0.0;
  }
  return cmd;
}

}  // namespace banyu_bt
