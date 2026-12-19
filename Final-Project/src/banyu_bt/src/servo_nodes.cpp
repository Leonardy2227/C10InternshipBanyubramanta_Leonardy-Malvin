#include "banyu_bt/servo_nodes.hpp"

namespace banyu_bt
{

namespace
{
double elapsedS(const std::chrono::steady_clock::time_point & start)
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}
}  // namespace

// ---------------------------------------------------------------------------
// ServoSet
// ---------------------------------------------------------------------------
ServoSet::ServoSet(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList ServoSet::providedPorts()
{
  return {
    BT::InputPort<double>("angle", 0.0, "Sudut joint servo (radian, -1.57..1.57)"),
    BT::InputPort<double>("wait_s", 1.5, "Waktu tunggu setelah publish"),
    BT::InputPort<double>("surge", 0.0, "Surge konstan selama tunggu servo (mis. tetap maju saat grip)"),
    BT::InputPort<double>("heave", 0.0, "Heave konstan selama tunggu servo (mis. tahan lantai)"),
    BT::InputPort<bool>("align_pipe", false, "True: jaga pipa di tengah selama tunggu servo"),
    BT::InputPort<double>("pipe_target_x", 0.0, "Target normalisasi errX pipa (-1..1)"),
    BT::InputPort<double>("pipe_kp_sway", 0.6, "Gain sway koreksi pipa"),
    BT::InputPort<double>("pipe_deadband", 0.02, "Deadband error pipa"),
    BT::InputPort<double>("pipe_min_cmd", 0.09, "Sway minimum koreksi pipa"),
    BT::InputPort<double>("pipe_max_cmd", 0.22, "Saturasi sway koreksi pipa"),
    BT::InputPort<bool>("hold_yaw", false, "True: jaga heading IMU tetap lurus"),
    BT::InputPort<bool>("use_saved_yaw", false, "True: kunci ke savedYaw + yaw_offset_deg"),
    BT::InputPort<double>("yaw_offset_deg", 180.0, "Offset derajat dari savedYaw"),
    BT::InputPort<double>("hold_yaw_kp", 1.4, "Gain koreksi yaw"),
    BT::InputPort<double>("hold_yaw_deadband_deg", 1.5, "Zona mati error yaw (derajat)"),
    BT::InputPort<double>("hold_yaw_min_cmd", 0.09, "Yaw minimum di atas deadzone RC"),
    BT::InputPort<double>("hold_yaw_max_cmd", 0.25, "Saturasi koreksi yaw"),
    BT::InputPort<bool>("hold_depth", false, "True: tahan kedalaman tertutup selama tunggu servo"),
    BT::InputPort<std::string>("hold_depth_limit", "", "'bottom'/'dock'/'top', atau kosong = depth awal"),
    BT::InputPort<double>("hold_depth_kp", 1.2, "Gain heave tahan kedalaman"),
    BT::InputPort<double>("hold_depth_deadband", 0.015, "Deadband kedalaman (meter)"),
    BT::InputPort<double>("hold_depth_min_cmd", 0.09, "Heave minimum tahan kedalaman"),
    BT::InputPort<double>("hold_depth_max_cmd", 0.22, "Saturasi heave tahan kedalaman"),
    BT::InputPort<bool>("hold_depth_no_up", false, "True: hanya dorong turun (<=0) saat ROV mulai naik, tidak pernah dorong naik"),
  };
}

BT::NodeStatus ServoSet::onStart()
{
  double angle = 0.0;
  getInput("angle", angle);
  getInput("wait_s", wait_s_);
  getInput("surge", surge_);
  getInput("heave", heave_);
  getInput("align_pipe", align_pipe_);
  getInput("pipe_target_x", pipe_target_x_);
  getInput("pipe_kp_sway", pipe_kp_sway_);
  getInput("pipe_deadband", pipe_deadband_);
  getInput("pipe_min_cmd", pipe_min_cmd_);
  getInput("pipe_max_cmd", pipe_max_cmd_);
  getInput("hold_yaw", hold_yaw_);
  getInput("use_saved_yaw", use_saved_yaw_);
  getInput("yaw_offset_deg", yaw_offset_deg_);
  getInput("hold_yaw_kp", hold_yaw_kp_);
  getInput("hold_yaw_deadband_deg", hold_yaw_deadband_deg_);
  getInput("hold_yaw_min_cmd", hold_yaw_min_cmd_);
  getInput("hold_yaw_max_cmd", hold_yaw_max_cmd_);
  getInput("hold_depth", hold_depth_);
  getInput("hold_depth_limit", hold_depth_limit_);
  getInput("hold_depth_kp", hold_depth_kp_);
  getInput("hold_depth_deadband", hold_depth_deadband_);
  getInput("hold_depth_min_cmd", hold_depth_min_cmd_);
  getInput("hold_depth_max_cmd", hold_depth_max_cmd_);
  getInput("hold_depth_no_up", hold_depth_no_up_);

  hold_yaw_active_ = false;
  if (hold_yaw_) {
    if (use_saved_yaw_ && ctx_->savedYaw().has_value()) {
      hold_yaw_target_ = wrapPi(*ctx_->savedYaw() + deg2rad(yaw_offset_deg_));
      hold_yaw_active_ = true;
    } else if (ctx_->yawRad().has_value()) {
      hold_yaw_target_ = *ctx_->yawRad();
      hold_yaw_active_ = true;
    }
  }

  hold_depth_active_ = false;
  if (hold_depth_) {
    const auto tgt = resolveHoldDepthTarget(*ctx_, hold_depth_limit_);
    if (tgt.has_value()) {
      hold_depth_target_ = *tgt;
      hold_depth_active_ = true;
    }
  }

  if (surge_ != 0.0 || heave_ != 0.0 || align_pipe_ || hold_yaw_active_ || hold_depth_active_) {
    const double sway = align_pipe_
      ? pipeAlignSwayCmd(
          *ctx_, pipe_target_x_, pipe_kp_sway_, pipe_deadband_, pipe_min_cmd_, pipe_max_cmd_)
      : 0.0;
    double yaw = 0.0;
    if (hold_yaw_active_) {
      const auto y = ctx_->yawRad();
      if (y.has_value()) {
        yaw = yawHoldControlCmd(
          hold_yaw_target_, *y, hold_yaw_kp_,
          deg2rad(hold_yaw_deadband_deg_), hold_yaw_min_cmd_, hold_yaw_max_cmd_);
      }
    }
    const double heave_cmd = hold_depth_active_
      ? depthHoldControlCmd(
          *ctx_, hold_depth_target_, hold_depth_kp_,
          hold_depth_deadband_, hold_depth_min_cmd_, hold_depth_max_cmd_, hold_depth_no_up_)
      : heave_;
    ctx_->publishCmd(surge_, sway, heave_cmd, yaw);
  }
  ctx_->setServo(angle);
  RCLCPP_INFO(
    ctx_->node()->get_logger(), "ServoSet: angle %.2f rad, tunggu %.1f s",
    angle, wait_s_);
  start_ = std::chrono::steady_clock::now();
  return (wait_s_ <= 0.0) ? BT::NodeStatus::SUCCESS : BT::NodeStatus::RUNNING;
}

BT::NodeStatus ServoSet::onRunning()
{
  if (surge_ != 0.0 || heave_ != 0.0 || align_pipe_ || hold_yaw_active_ || hold_depth_active_) {
    const double sway = align_pipe_
      ? pipeAlignSwayCmd(
          *ctx_, pipe_target_x_, pipe_kp_sway_, pipe_deadband_, pipe_min_cmd_, pipe_max_cmd_)
      : 0.0;
    double yaw = 0.0;
    if (hold_yaw_active_) {
      const auto y = ctx_->yawRad();
      if (y.has_value()) {
        yaw = yawHoldControlCmd(
          hold_yaw_target_, *y, hold_yaw_kp_,
          deg2rad(hold_yaw_deadband_deg_), hold_yaw_min_cmd_, hold_yaw_max_cmd_);
      }
    }
    const double heave_cmd = hold_depth_active_
      ? depthHoldControlCmd(
          *ctx_, hold_depth_target_, hold_depth_kp_,
          hold_depth_deadband_, hold_depth_min_cmd_, hold_depth_max_cmd_, hold_depth_no_up_)
      : heave_;
    ctx_->publishCmd(surge_, sway, heave_cmd, yaw);
  }
  return (elapsedS(start_) >= wait_s_) ? BT::NodeStatus::SUCCESS : BT::NodeStatus::RUNNING;
}

void ServoSet::onHalted()
{
  if (surge_ != 0.0 || heave_ != 0.0 || align_pipe_ || hold_yaw_active_ || hold_depth_active_) {
    ctx_->publishZero();
  }
}

// ---------------------------------------------------------------------------
// GripperTiltSet
// ---------------------------------------------------------------------------
GripperTiltSet::GripperTiltSet(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList GripperTiltSet::providedPorts()
{
  return {
    BT::InputPort<double>("angle", 0.0, "Sudut tilt gripper (radian, 0=lurus depan)"),
    BT::InputPort<double>("wait_s", 0.5, "Waktu tunggu setelah publish"),
  };
}

BT::NodeStatus GripperTiltSet::onStart()
{
  double angle = 0.0;
  getInput("angle", angle);
  getInput("wait_s", wait_s_);

  ctx_->setTilt(angle);
  RCLCPP_INFO(
    ctx_->node()->get_logger(), "GripperTiltSet: angle %.2f rad, tunggu %.1f s",
    angle, wait_s_);
  start_ = std::chrono::steady_clock::now();
  return (wait_s_ <= 0.0) ? BT::NodeStatus::SUCCESS : BT::NodeStatus::RUNNING;
}

BT::NodeStatus GripperTiltSet::onRunning()
{
  return (elapsedS(start_) >= wait_s_) ? BT::NodeStatus::SUCCESS : BT::NodeStatus::RUNNING;
}

void GripperTiltSet::onHalted()
{
}

// ---------------------------------------------------------------------------
// SuctionAttach
// ---------------------------------------------------------------------------
SuctionAttach::SuctionAttach(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList SuctionAttach::providedPorts()
{
  return {
    BT::InputPort<double>("wait_s", 1.0, "Waktu tunggu setelah kirim attach"),
    BT::InputPort<bool>("require_confirm", false, "True: gagal jika payload belum terkunci"),
    BT::InputPort<double>("surge", 0.0, "Surge konstan selama tunggu konfirmasi grip (mis. tetap maju saat grip)"),
    BT::InputPort<double>("heave", 0.0, "Heave konstan selama tunggu konfirmasi grip (mis. tahan lantai)"),
    BT::InputPort<bool>("align_pipe", false, "True: jaga pipa di tengah selama tunggu grip"),
    BT::InputPort<double>("pipe_target_x", 0.0, "Target normalisasi errX pipa (-1..1)"),
    BT::InputPort<double>("pipe_kp_sway", 0.6, "Gain sway koreksi pipa"),
    BT::InputPort<double>("pipe_deadband", 0.02, "Deadband error pipa"),
    BT::InputPort<double>("pipe_min_cmd", 0.09, "Sway minimum koreksi pipa"),
    BT::InputPort<double>("pipe_max_cmd", 0.22, "Saturasi sway koreksi pipa"),
    BT::InputPort<bool>("hold_yaw", false, "True: jaga heading IMU tetap lurus"),
    BT::InputPort<bool>("use_saved_yaw", false, "True: kunci ke savedYaw + yaw_offset_deg"),
    BT::InputPort<double>("yaw_offset_deg", 180.0, "Offset derajat dari savedYaw"),
    BT::InputPort<double>("hold_yaw_kp", 1.4, "Gain koreksi yaw"),
    BT::InputPort<double>("hold_yaw_deadband_deg", 1.5, "Zona mati error yaw (derajat)"),
    BT::InputPort<double>("hold_yaw_min_cmd", 0.09, "Yaw minimum di atas deadzone RC"),
    BT::InputPort<double>("hold_yaw_max_cmd", 0.25, "Saturasi koreksi yaw"),
    BT::InputPort<bool>("hold_depth", false, "True: tahan kedalaman tertutup selama tunggu grip"),
    BT::InputPort<std::string>("hold_depth_limit", "", "'bottom'/'dock'/'top', atau kosong = depth awal"),
    BT::InputPort<double>("hold_depth_kp", 1.2, "Gain heave tahan kedalaman"),
    BT::InputPort<double>("hold_depth_deadband", 0.015, "Deadband kedalaman (meter)"),
    BT::InputPort<double>("hold_depth_min_cmd", 0.09, "Heave minimum tahan kedalaman"),
    BT::InputPort<double>("hold_depth_max_cmd", 0.22, "Saturasi heave tahan kedalaman"),
    BT::InputPort<bool>("hold_depth_no_up", false, "True: hanya dorong turun (<=0) saat ROV mulai naik, tidak pernah dorong naik"),
  };
}

BT::NodeStatus SuctionAttach::onStart()
{
  getInput("wait_s", wait_s_);
  getInput("require_confirm", require_confirm_);
  getInput("surge", surge_);
  getInput("heave", heave_);
  getInput("align_pipe", align_pipe_);
  getInput("pipe_target_x", pipe_target_x_);
  getInput("pipe_kp_sway", pipe_kp_sway_);
  getInput("pipe_deadband", pipe_deadband_);
  getInput("pipe_min_cmd", pipe_min_cmd_);
  getInput("pipe_max_cmd", pipe_max_cmd_);
  getInput("hold_yaw", hold_yaw_);
  getInput("use_saved_yaw", use_saved_yaw_);
  getInput("yaw_offset_deg", yaw_offset_deg_);
  getInput("hold_yaw_kp", hold_yaw_kp_);
  getInput("hold_yaw_deadband_deg", hold_yaw_deadband_deg_);
  getInput("hold_yaw_min_cmd", hold_yaw_min_cmd_);
  getInput("hold_yaw_max_cmd", hold_yaw_max_cmd_);
  getInput("hold_depth", hold_depth_);
  getInput("hold_depth_limit", hold_depth_limit_);
  getInput("hold_depth_kp", hold_depth_kp_);
  getInput("hold_depth_deadband", hold_depth_deadband_);
  getInput("hold_depth_min_cmd", hold_depth_min_cmd_);
  getInput("hold_depth_max_cmd", hold_depth_max_cmd_);
  getInput("hold_depth_no_up", hold_depth_no_up_);

  hold_yaw_active_ = false;
  if (hold_yaw_) {
    if (use_saved_yaw_ && ctx_->savedYaw().has_value()) {
      hold_yaw_target_ = wrapPi(*ctx_->savedYaw() + deg2rad(yaw_offset_deg_));
      hold_yaw_active_ = true;
    } else if (ctx_->yawRad().has_value()) {
      hold_yaw_target_ = *ctx_->yawRad();
      hold_yaw_active_ = true;
    }
  }

  hold_depth_active_ = false;
  if (hold_depth_) {
    const auto tgt = resolveHoldDepthTarget(*ctx_, hold_depth_limit_);
    if (tgt.has_value()) {
      hold_depth_target_ = *tgt;
      hold_depth_active_ = true;
    }
  }

  confirmed_logged_ = false;
  const bool hold_motion = (
    surge_ != 0.0 || heave_ != 0.0 || align_pipe_ || hold_yaw_active_ || hold_depth_active_);
  if (hold_motion) {
    const double sway = align_pipe_
      ? pipeAlignSwayCmd(
          *ctx_, pipe_target_x_, pipe_kp_sway_, pipe_deadband_, pipe_min_cmd_, pipe_max_cmd_)
      : 0.0;
    double yaw = 0.0;
    if (hold_yaw_active_) {
      const auto y = ctx_->yawRad();
      if (y.has_value()) {
        yaw = yawHoldControlCmd(
          hold_yaw_target_, *y, hold_yaw_kp_,
          deg2rad(hold_yaw_deadband_deg_), hold_yaw_min_cmd_, hold_yaw_max_cmd_);
      }
    }
    const double heave_cmd = hold_depth_active_
      ? depthHoldControlCmd(
          *ctx_, hold_depth_target_, hold_depth_kp_,
          hold_depth_deadband_, hold_depth_min_cmd_, hold_depth_max_cmd_, hold_depth_no_up_)
      : heave_;
    ctx_->publishCmd(surge_, sway, heave_cmd, yaw);
  }
  ctx_->attachPayload();
  start_ = std::chrono::steady_clock::now();
  last_attach_send_ = start_;
  if (ctx_->isGripperAttached()) {
    confirmed_logged_ = true;
    RCLCPP_INFO(
      ctx_->node()->get_logger(),
      ">>> GRIP BERHASIL! Payload sudah terkunci di capit gripper.");
    if (hold_motion) {
      ctx_->publishZero();
    }
    return BT::NodeStatus::SUCCESS;
  }
  if (wait_s_ <= 0.0 && !require_confirm_) {
    if (hold_motion) {
      ctx_->publishZero();
    }
    return BT::NodeStatus::SUCCESS;
  }
  return BT::NodeStatus::RUNNING;
}

BT::NodeStatus SuctionAttach::onRunning()
{
  const bool hold_motion = (
    surge_ != 0.0 || heave_ != 0.0 || align_pipe_ || hold_yaw_active_ || hold_depth_active_);
  if (ctx_->isGripperAttached()) {
    if (!confirmed_logged_) {
      confirmed_logged_ = true;
      RCLCPP_INFO(
        ctx_->node()->get_logger(),
        ">>> GRIP BERHASIL! Payload terkunci di capit gripper.");
    }
    if (hold_motion) {
      ctx_->publishZero();
    }
    return BT::NodeStatus::SUCCESS;
  }
  if (elapsedS(start_) >= wait_s_) {
    RCLCPP_WARN(
      ctx_->node()->get_logger(),
      "SuctionAttach: belum ada konfirmasi grip (/model/vaquita/gripper_attached=false).");
    if (hold_motion) {
      ctx_->publishZero();
    }
    return require_confirm_ ? BT::NodeStatus::FAILURE : BT::NodeStatus::SUCCESS;
  }
  if (elapsedS(last_attach_send_) >= 0.25) {
    ctx_->attachPayload();
    last_attach_send_ = std::chrono::steady_clock::now();
  }
  if (hold_motion) {
    const double sway = align_pipe_
      ? pipeAlignSwayCmd(
          *ctx_, pipe_target_x_, pipe_kp_sway_, pipe_deadband_, pipe_min_cmd_, pipe_max_cmd_)
      : 0.0;
    double yaw = 0.0;
    if (hold_yaw_active_) {
      const auto y = ctx_->yawRad();
      if (y.has_value()) {
        yaw = yawHoldControlCmd(
          hold_yaw_target_, *y, hold_yaw_kp_,
          deg2rad(hold_yaw_deadband_deg_), hold_yaw_min_cmd_, hold_yaw_max_cmd_);
      }
    }
    const double heave_cmd = hold_depth_active_
      ? depthHoldControlCmd(
          *ctx_, hold_depth_target_, hold_depth_kp_,
          hold_depth_deadband_, hold_depth_min_cmd_, hold_depth_max_cmd_, hold_depth_no_up_)
      : heave_;
    ctx_->publishCmd(surge_, sway, heave_cmd, yaw);
  }
  return BT::NodeStatus::RUNNING;
}

void SuctionAttach::onHalted()
{
  if (surge_ != 0.0 || heave_ != 0.0 || align_pipe_ || hold_yaw_active_ || hold_depth_active_) {
    ctx_->publishZero();
  }
}

// ---------------------------------------------------------------------------
// SuctionDetach
// ---------------------------------------------------------------------------
SuctionDetach::SuctionDetach(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList SuctionDetach::providedPorts()
{
  return {
    BT::InputPort<double>("wait_s", 1.2, "Waktu tunggu setelah kirim detach"),
    BT::InputPort<bool>("open_servo", true, "True: buka servo capit saat detach"),
    BT::InputPort<double>("servo_angle", 0.50, "Sudut buka servo capit (rad)"),
  };
}

BT::NodeStatus SuctionDetach::onStart()
{
  getInput("wait_s", wait_s_);
  getInput("open_servo", open_servo_);
  getInput("servo_angle", servo_angle_);

  ctx_->publishZero();
  ctx_->detachPayload();
  if (open_servo_) {
    ctx_->setServo(servo_angle_);
  }
  start_ = std::chrono::steady_clock::now();
  last_detach_send_ = start_;
  return (wait_s_ <= 0.0 && !ctx_->isGripperAttached())
    ? BT::NodeStatus::SUCCESS
    : BT::NodeStatus::RUNNING;
}

BT::NodeStatus SuctionDetach::onRunning()
{
  ctx_->publishZero();
  if (ctx_->isGripperAttached() && elapsedS(last_detach_send_) >= 0.25) {
    ctx_->detachPayload();
    if (open_servo_) {
      ctx_->setServo(servo_angle_);
    }
    last_detach_send_ = std::chrono::steady_clock::now();
  }
  if (elapsedS(start_) >= wait_s_) {
    if (ctx_->isGripperAttached()) {
      RCLCPP_WARN(
        ctx_->node()->get_logger(),
        "SuctionDetach: /model/vaquita/gripper_attached masih true setelah %.2f s.",
        wait_s_);
    } else {
      RCLCPP_INFO(
        ctx_->node()->get_logger(),
        ">>> DETACH BERHASIL! Payload sudah dilepas dari capit gripper.");
    }
    return BT::NodeStatus::SUCCESS;
  }
  return BT::NodeStatus::RUNNING;
}

void SuctionDetach::onHalted()
{
  ctx_->publishZero();
}

// ---------------------------------------------------------------------------
// SetFlightMode
// ---------------------------------------------------------------------------
SetFlightMode::SetFlightMode(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList SetFlightMode::providedPorts()
{
  return {
    BT::InputPort<std::string>("mode", "ALT_HOLD", "Mode terbang ArduSub (MANUAL/STABILIZE/ALT_HOLD)"),
    BT::InputPort<double>("timeout_s", 3.0, "Batas tunggu respon /mavros/set_mode"),
  };
}

BT::NodeStatus SetFlightMode::onStart()
{
  getInput("mode", mode_);
  getInput("timeout_s", timeout_s_);
  start_ = std::chrono::steady_clock::now();
  sent_ = false;
  ctx_->publishZero();

  if (ctx_->isSetModeReady()) {
    future_ = ctx_->setFlightModeAsync(mode_);
    sent_ = true;
  }
  return BT::NodeStatus::RUNNING;
}

BT::NodeStatus SetFlightMode::onRunning()
{
  if (!sent_ && ctx_->isSetModeReady()) {
    future_ = ctx_->setFlightModeAsync(mode_);
    sent_ = true;
  }

  if (sent_ && future_.valid() &&
      future_.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready)
  {
    const auto res = future_.get();
    if (res && res->mode_sent) {
      RCLCPP_INFO(
        ctx_->node()->get_logger(), "SetFlightMode: pindah ke '%s' berhasil.", mode_.c_str());
      return BT::NodeStatus::SUCCESS;
    }
    RCLCPP_ERROR(
      ctx_->node()->get_logger(), "SetFlightMode: gagal pindah ke '%s'.", mode_.c_str());
    return BT::NodeStatus::FAILURE;
  }

  if (elapsedS(start_) >= timeout_s_) {
    RCLCPP_ERROR(
      ctx_->node()->get_logger(), "SetFlightMode: timeout menunggu '%s' (%.1f s).",
      mode_.c_str(), timeout_s_);
    return BT::NodeStatus::FAILURE;
  }
  return BT::NodeStatus::RUNNING;
}

void SetFlightMode::onHalted()
{
  sent_ = false;
}

// ---------------------------------------------------------------------------
// SafeStop
// ---------------------------------------------------------------------------
SafeStop::SafeStop(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList SafeStop::providedPorts()
{
  return {};
}

BT::NodeStatus SafeStop::onStart()
{
  ctx_->publishZero();
  ctx_->setServo(ctx_->params().servo_safe);
  ctx_->setTilt(0.0);
  if (ctx_->isSetModeReady()) {
    ctx_->setFlightModeAsync("MANUAL");
  }
  RCLCPP_ERROR(
    ctx_->node()->get_logger(),
    ">>> SAFE STOP: gerak nol, servo aman (%.2f rad), mode MANUAL.",
    ctx_->params().servo_safe);
  return BT::NodeStatus::FAILURE;
}

BT::NodeStatus SafeStop::onRunning()
{
  return BT::NodeStatus::FAILURE;
}

void SafeStop::onHalted()
{
  ctx_->publishZero();
}

}  // namespace banyu_bt
