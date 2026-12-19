#include "banyu_bt/depth_nodes.hpp"

namespace banyu_bt
{

namespace
{
BT::NodeStatus driveToTargetDepth(
  const MissionContext::Ptr & ctx, const char * tag, double target_depth,
  double kp, double tolerance_m, double min_cmd, double max_cmd,
  double sway = 0.0, double yaw = 0.0)
{
  const auto depth = ctx->depth();
  if (!depth.has_value()) {
    RCLCPP_ERROR(ctx->node()->get_logger(), "%s: data depth hilang.", tag);
    ctx->publishZero();
    return BT::NodeStatus::FAILURE;
  }

  const double err = target_depth - *depth;
  if (std::fabs(err) <= tolerance_m) {
    ctx->publishZero();
    RCLCPP_INFO(
      ctx->node()->get_logger(), "%s: selesai di depth %.3f m (error %.3f m)",
      tag, *depth, err);
    return BT::NodeStatus::SUCCESS;
  }

  double cmd = kp * err;
  if (std::fabs(cmd) < min_cmd) {
    cmd = std::copysign(min_cmd, err);
  }
  cmd = clampCmd(cmd, max_cmd);
  RCLCPP_INFO_THROTTLE(
    ctx->node()->get_logger(), *ctx->node()->get_clock(), 2000,
    "%s: depth %.3f (target %.3f, err %.3f) -> heave %.2f",
    tag, *depth, target_depth, err, cmd);
  ctx->publishCmd(0.0, sway, cmd, yaw);
  return BT::NodeStatus::RUNNING;
}
}  // namespace

AtDepthLimit::AtDepthLimit(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::ConditionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList AtDepthLimit::providedPorts()
{
  return {
    BT::InputPort<std::string>("limit", "bottom", "'bottom', 'dock', 'top', atau 'release'"),
    BT::InputPort<double>("tolerance", 0.0, "Toleransi tambahan (meter)"),
  };
}

BT::NodeStatus AtDepthLimit::tick()
{
  std::string limit = "bottom";
  double tolerance = 0.0;
  getInput("limit", limit);
  getInput("tolerance", tolerance);

  const auto depth = ctx_->depth();
  if (!depth.has_value()) {
    return BT::NodeStatus::FAILURE;
  }

  const auto & p = ctx_->params();
  // rel_alt negatif saat menyelam (lebih dalam = nilai lebih negatif).
  if (limit == "bottom") {
    if (*depth <= p.depth_bottom + tolerance) {
      RCLCPP_INFO(
        ctx_->node()->get_logger(),
        "AtDepthLimit[%s]: target %s tercapai (depth=%.3f m, limit=%.3f m, tol=%.3f m).",
        name().c_str(), limit.c_str(), *depth, p.depth_bottom, tolerance);
      return BT::NodeStatus::SUCCESS;
    }
    return BT::NodeStatus::FAILURE;
  }
  if (limit == "dock") {
    if (*depth <= p.depth_dock + tolerance) {
      RCLCPP_INFO(
        ctx_->node()->get_logger(),
        "AtDepthLimit[%s]: target %s tercapai (depth=%.3f m, limit=%.3f m, tol=%.3f m).",
        name().c_str(), limit.c_str(), *depth, p.depth_dock, tolerance);
      return BT::NodeStatus::SUCCESS;
    }
    return BT::NodeStatus::FAILURE;
  }
  if (limit == "top") {
    if (*depth >= p.depth_top - tolerance) {
      RCLCPP_INFO(
        ctx_->node()->get_logger(),
        "AtDepthLimit[%s]: target %s tercapai (depth=%.3f m, limit=%.3f m, tol=%.3f m).",
        name().c_str(), limit.c_str(), *depth, p.depth_top, tolerance);
      return BT::NodeStatus::SUCCESS;
    }
    return BT::NodeStatus::FAILURE;
  }
  if (limit == "release") {
    const double tol = std::max(0.015, tolerance);
    if (std::fabs(*depth - p.depth_release) <= tol) {
      RCLCPP_INFO(
        ctx_->node()->get_logger(),
        "AtDepthLimit[%s]: target %s tercapai (depth=%.3f m, limit=%.3f m, tol=%.3f m).",
        name().c_str(), limit.c_str(), *depth, p.depth_release, tol);
      return BT::NodeStatus::SUCCESS;
    }
    return BT::NodeStatus::FAILURE;
  }

  RCLCPP_WARN_THROTTLE(
    ctx_->node()->get_logger(), *ctx_->node()->get_clock(), 2000,
    "AtDepthLimit: limit='%s' tidak dikenal (pakai 'bottom'/'dock'/'top'/'release').",
    limit.c_str());
  return BT::NodeStatus::FAILURE;
}

// ---------------------------------------------------------------------------
// AscendBy
// ---------------------------------------------------------------------------
AscendBy::AscendBy(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList AscendBy::providedPorts()
{
  return {
    BT::InputPort<double>("delta_m", 0.1, "+ = naik menuju permukaan (meter)"),
    BT::InputPort<double>("kp", 0.8, "Gain proporsional depth"),
    BT::InputPort<double>("tolerance", 0.03, "Toleransi berhenti (meter)"),
    BT::InputPort<double>("max_cmd", 0.35, "Saturasi perintah heave"),
    BT::InputPort<double>("min_cmd", 0.15, "Heave minimum di atas deadzone RC"),
  };
}

BT::NodeStatus AscendBy::onStart()
{
  getInput("delta_m", delta_m_);
  getInput("kp", kp_);
  getInput("tolerance", tolerance_m_);
  getInput("max_cmd", max_cmd_);
  getInput("min_cmd", min_cmd_);

  const auto depth = ctx_->depth();
  if (!depth.has_value()) {
    RCLCPP_ERROR(ctx_->node()->get_logger(), "AscendBy: belum ada data depth.");
    return BT::NodeStatus::FAILURE;
  }
  target_depth_ = *depth + delta_m_;
  RCLCPP_INFO(
    ctx_->node()->get_logger(), "AscendBy: %.2f -> %.2f (delta %.2f m)",
    *depth, target_depth_, delta_m_);
  return BT::NodeStatus::RUNNING;
}

BT::NodeStatus AscendBy::onRunning()
{
  return driveToTargetDepth(
    ctx_, "AscendBy", target_depth_, kp_, tolerance_m_, min_cmd_, max_cmd_);
}

void AscendBy::onHalted()
{
  ctx_->publishZero();
}

// ---------------------------------------------------------------------------
// SaveDepth
// ---------------------------------------------------------------------------
SaveDepth::SaveDepth(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::SyncActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList SaveDepth::providedPorts()
{
  return {};
}

BT::NodeStatus SaveDepth::tick()
{
  if (!ctx_->saveDepth()) {
    RCLCPP_ERROR(ctx_->node()->get_logger(), "SaveDepth: belum ada data depth.");
    return BT::NodeStatus::FAILURE;
  }
  RCLCPP_INFO(
    ctx_->node()->get_logger(), "SaveDepth: kedalaman disimpan = %.3f m",
    *ctx_->savedDepth());
  return BT::NodeStatus::SUCCESS;
}

// ---------------------------------------------------------------------------
// GoToSavedDepth
// ---------------------------------------------------------------------------
GoToSavedDepth::GoToSavedDepth(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList GoToSavedDepth::providedPorts()
{
  return {
    BT::InputPort<double>("kp", 0.8, "Gain proporsional depth"),
    BT::InputPort<double>("tolerance", 0.04, "Toleransi berhenti (meter)"),
    BT::InputPort<double>("max_cmd", 0.35, "Saturasi perintah heave"),
    BT::InputPort<double>("min_cmd", 0.15, "Heave minimum di atas deadzone RC"),
    BT::InputPort<bool>("align_pipe", false, "True: jaga pipa di tengah selama turun"),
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
  };
}

BT::NodeStatus GoToSavedDepth::onStart()
{
  getInput("kp", kp_);
  getInput("tolerance", tolerance_m_);
  getInput("max_cmd", max_cmd_);
  getInput("min_cmd", min_cmd_);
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

  const auto saved = ctx_->savedDepth();
  if (!saved.has_value()) {
    RCLCPP_ERROR(ctx_->node()->get_logger(), "GoToSavedDepth: belum ada depth tersimpan.");
    return BT::NodeStatus::FAILURE;
  }
  target_depth_ = *saved;
  RCLCPP_INFO(
    ctx_->node()->get_logger(), "GoToSavedDepth: menuju kedalaman tersimpan %.3f m",
    target_depth_);
  return BT::NodeStatus::RUNNING;
}

BT::NodeStatus GoToSavedDepth::onRunning()
{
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
  return driveToTargetDepth(
    ctx_, "GoToSavedDepth", target_depth_, kp_, tolerance_m_, min_cmd_, max_cmd_, sway, yaw);
}

void GoToSavedDepth::onHalted()
{
  ctx_->publishZero();
}

}  // namespace banyu_bt
