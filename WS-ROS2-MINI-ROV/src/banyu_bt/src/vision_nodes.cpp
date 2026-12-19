#include "banyu_bt/vision_nodes.hpp"

namespace banyu_bt
{

QRVisible::QRVisible(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::ConditionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList QRVisible::providedPorts()
{
  return {
    BT::InputPort<int>("min_frames", 3, "Consecutive visible frames needed"),
    BT::InputPort<int>("hold_frames", 2, "Keep true this many ticks after loss"),
  };
}

BT::NodeStatus QRVisible::tick()
{
  int min_frames = 3;
  int hold_frames = 2;
  getInput("min_frames", min_frames);
  getInput("hold_frames", hold_frames);

  if (ctx_->qr.visibleFor(min_frames)) {
    hold_left_ = hold_frames;
    return BT::NodeStatus::SUCCESS;
  }
  if (hold_left_ > 0) {
    --hold_left_;
    return BT::NodeStatus::SUCCESS;
  }
  return BT::NodeStatus::FAILURE;
}

// ---------------------------------------------------------------------------
QRGone::QRGone(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::ConditionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList QRGone::providedPorts()
{
  return {
    BT::InputPort<int>("frames", 5, "Consecutive lost frames needed"),
  };
}

BT::NodeStatus QRGone::tick()
{
  int frames = 5;
  getInput("frames", frames);
  return ctx_->qr.lostFor(frames) ? BT::NodeStatus::SUCCESS : BT::NodeStatus::FAILURE;
}

// ---------------------------------------------------------------------------
QRCloseEnough::QRCloseEnough(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::ConditionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList QRCloseEnough::providedPorts()
{
  return {
    BT::InputPort<int>("margin_px", 40, "Box within this margin of any image edge"),
    BT::InputPort<double>("close_ratio", 0.35, "Box width / image width considered close"),
    BT::InputPort<int>("min_frames", 3, "Consecutive visible frames needed"),
  };
}

BT::NodeStatus QRCloseEnough::tick()
{
  int margin_px = 40;
  double close_ratio = 0.35;
  int min_frames = 3;
  getInput("margin_px", margin_px);
  getInput("close_ratio", close_ratio);
  getInput("min_frames", min_frames);

  if (!ctx_->qr.visibleFor(min_frames)) {
    return BT::NodeStatus::FAILURE;
  }
  const auto & f = ctx_->qr.frame;
  if (f.widthRatio() >= close_ratio || f.touchesEdge(static_cast<double>(margin_px))) {
    return BT::NodeStatus::SUCCESS;
  }
  return BT::NodeStatus::FAILURE;
}

// ---------------------------------------------------------------------------
QRAligned::QRAligned(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::ConditionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList QRAligned::providedPorts()
{
  return {
    BT::InputPort<double>("align_ratio", 0.12, "|error_x| considered aligned"),
    BT::InputPort<double>(
      "align_ratio_y", -1.0, "|errY - target_y| dianggap tengah (<=0: abaikan Y)"),
    BT::InputPort<double>("target_x", 0.0, "Target normalisasi errX"),
    BT::InputPort<double>("target_y", 0.0, "Target normalisasi errY"),
    BT::InputPort<int>("min_frames", 3, "Consecutive aligned frames needed"),
    BT::InputPort<int>("hold_frames", 2, "Keep true this many ticks after drift"),
    BT::InputPort<double>("max_vel_sway", 0.0, "Batas kecepatan lateral saat aligned (m/s, <=0: abaikan)"),
    BT::InputPort<double>("min_duration_s", 0.0, "Durasi kontinu harus tetap sejajar sebelum SUCCESS (detik, <=0: abaikan)"),
  };
}

BT::NodeStatus QRAligned::tick()
{
  double align_ratio = 0.12;
  double align_ratio_y = -1.0;
  double target_x = 0.0;
  double target_y = 0.0;
  int min_frames = 3;
  int hold_frames = 2;
  double max_vel_sway = 0.0;
  double min_duration_s = 0.0;
  getInput("align_ratio", align_ratio);
  getInput("align_ratio_y", align_ratio_y);
  getInput("target_x", target_x);
  getInput("target_y", target_y);
  getInput("min_frames", min_frames);
  getInput("hold_frames", hold_frames);
  getInput("max_vel_sway", max_vel_sway);
  getInput("min_duration_s", min_duration_s);

  const auto now = std::chrono::steady_clock::now();
  if (has_last_tick_ && std::chrono::duration<double>(now - last_tick_time_).count() > 2.0) {
    consec_aligned_ = 0;
    in_align_window_ = false;
    lost_grace_ticks_ = 0;
    hold_left_ = 0;
    logged_ = false;
  }
  last_tick_time_ = now;
  has_last_tick_ = true;

  if (max_vel_sway > 0.0) {
    if (const auto p = ctx_->poseXY(); p.has_value()) {
      if (has_prev_pose_) {
        const double dt = std::chrono::duration<double>(now - prev_pose_time_).count();
        if (dt >= 0.02) {
          const double dx = p->x - prev_pose_x_;
          const double dy = p->y - prev_pose_y_;
          const double v_raw = (dx * std::sin(p->yaw) - dy * std::cos(p->yaw)) / dt;
          v_right_est_ = 0.5 * v_right_est_ + 0.5 * clampCmd(v_raw, 0.5);
          prev_pose_x_ = p->x;
          prev_pose_y_ = p->y;
          prev_pose_time_ = now;
        }
      } else {
        prev_pose_x_ = p->x;
        prev_pose_y_ = p->y;
        prev_pose_time_ = now;
        has_prev_pose_ = true;
      }
    }
  }

  const int req_frames = std::max(1, min_frames);
  if (ctx_->qr.visibleFor(1)) {
    lost_grace_ticks_ = 0;
    if (ctx_->qr.last_update != last_det_update_) {
      last_det_update_ = ctx_->qr.last_update;
      const double ex = ctx_->qr.frame.errX() - target_x;
      const double ey = ctx_->qr.frame.errY() - target_y;
      const bool x_ok = std::fabs(ex) <= align_ratio;
      const bool y_ok = (align_ratio_y <= 0.0) || (std::fabs(ey) <= align_ratio_y);
      const bool vel_ok =
        (max_vel_sway <= 0.0) || (!has_prev_pose_) || (std::fabs(v_right_est_) <= max_vel_sway);
      if (x_ok && y_ok && vel_ok) {
        ++consec_aligned_;
        if (!in_align_window_) {
          in_align_window_ = true;
          align_start_ = now;
        }
      } else {
        consec_aligned_ = 0;
        in_align_window_ = false;
      }
    }
    if (in_align_window_ && max_vel_sway > 0.0 && has_prev_pose_ &&
        std::fabs(v_right_est_) > max_vel_sway)
    {
      consec_aligned_ = 0;
      in_align_window_ = false;
    }
    const double held_s = in_align_window_
      ? std::chrono::duration<double>(now - align_start_).count()
      : 0.0;
    const bool dur_ok = (min_duration_s <= 0.0) || (in_align_window_ && held_s >= min_duration_s);
    if (consec_aligned_ >= req_frames && dur_ok) {
      hold_left_ = hold_frames;
      if (!logged_) {
        logged_ = true;
        RCLCPP_INFO(
          ctx_->node()->get_logger(),
          "QRAligned: QR sejajar stabil (errX=%.3f, v_right=%.3f, held=%.2fs, target=%.3f).",
          ctx_->qr.frame.errX(), v_right_est_, held_s, target_x);
      }
      return BT::NodeStatus::SUCCESS;
    }
    hold_left_ = 0;
    return BT::NodeStatus::FAILURE;
  }

  if (min_duration_s > 0.0) {
    ++lost_grace_ticks_;
    if (lost_grace_ticks_ > 10) {
      consec_aligned_ = 0;
      in_align_window_ = false;
    }
    hold_left_ = 0;
    return BT::NodeStatus::FAILURE;
  }

  consec_aligned_ = 0;
  in_align_window_ = false;
  if (hold_left_ > 0) {
    --hold_left_;
    return BT::NodeStatus::SUCCESS;
  }
  return BT::NodeStatus::FAILURE;
}

// ---------------------------------------------------------------------------
QRDecoded::QRDecoded(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::ConditionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList QRDecoded::providedPorts()
{
  return {};
}

BT::NodeStatus QRDecoded::tick()
{
  if (ctx_->qr_text.empty()) {
    return BT::NodeStatus::FAILURE;
  }
  if (config().blackboard) {
    config().blackboard->set("qr_text", ctx_->qr_text);
  }
  if (!logged_) {
    logged_ = true;
    RCLCPP_INFO(
      ctx_->node()->get_logger(), "QRDecoded: '%s'", ctx_->qr_text.c_str());
  }
  return BT::NodeStatus::SUCCESS;
}

// ---------------------------------------------------------------------------
LetterVisible::LetterVisible(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::ConditionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList LetterVisible::providedPorts()
{
  return {
    BT::InputPort<int>("min_frames", 3, "Consecutive visible frames needed"),
    BT::InputPort<int>("hold_frames", 2, "Keep true this many ticks after loss"),
    BT::InputPort<std::string>("target", "A", "Expected class name (for logging)"),
    BT::InputPort<double>("min_err_x", -2.0, "Batas bawah normalisasi errX huruf (-1..1)"),
    BT::InputPort<double>("max_err_x", 2.0, "Batas atas normalisasi errX huruf (-1..1)"),
  };
}

BT::NodeStatus LetterVisible::tick()
{
  int min_frames = 3;
  int hold_frames = 2;
  std::string target = "A";
  double min_err_x = -2.0;
  double max_err_x = 2.0;
  getInput("min_frames", min_frames);
  getInput("hold_frames", hold_frames);
  getInput("target", target);
  getInput("min_err_x", min_err_x);
  getInput("max_err_x", max_err_x);

  if (ctx_->letter.visibleFor(min_frames)) {
    const double ex = ctx_->letter.frame.errX();
    if (ex >= min_err_x && ex <= max_err_x) {
      hold_left_ = hold_frames;
      if (!logged_) {
        logged_ = true;
        RCLCPP_INFO(
          ctx_->node()->get_logger(),
          "LetterVisible: huruf '%s' terdeteksi di errX=%.3f (range [%.2f, %.2f]).",
          target.c_str(), ex, min_err_x, max_err_x);
      }
      return BT::NodeStatus::SUCCESS;
    }
    hold_left_ = 0;
    return BT::NodeStatus::FAILURE;
  }
  if (hold_left_ > 0) {
    --hold_left_;
    return BT::NodeStatus::SUCCESS;
  }
  return BT::NodeStatus::FAILURE;
}

// ---------------------------------------------------------------------------
PipeVisible::PipeVisible(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::ConditionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList PipeVisible::providedPorts()
{
  return {
    BT::InputPort<int>("min_frames", 3, "Frame terlihat berturut-turut"),
    BT::InputPort<int>("hold_frames", 2, "Tahan true setelah hilang"),
  };
}

BT::NodeStatus PipeVisible::tick()
{
  int min_frames = 3;
  int hold_frames = 2;
  getInput("min_frames", min_frames);
  getInput("hold_frames", hold_frames);

  if (ctx_->pipe.visibleFor(min_frames)) {
    hold_left_ = hold_frames;
    if (!logged_) {
      logged_ = true;
      RCLCPP_INFO(ctx_->node()->get_logger(), "PipeVisible: pipa terdeteksi.");
    }
    return BT::NodeStatus::SUCCESS;
  }
  if (hold_left_ > 0) {
    --hold_left_;
    return BT::NodeStatus::SUCCESS;
  }
  return BT::NodeStatus::FAILURE;
}

// ---------------------------------------------------------------------------
PipeGone::PipeGone(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::ConditionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList PipeGone::providedPorts()
{
  return {
    BT::InputPort<int>("frames", 8, "Consecutive lost frames needed"),
  };
}

BT::NodeStatus PipeGone::tick()
{
  int frames = 8;
  getInput("frames", frames);
  return ctx_->pipe.lostFor(frames) ? BT::NodeStatus::SUCCESS : BT::NodeStatus::FAILURE;
}

// ---------------------------------------------------------------------------
PipeAligned::PipeAligned(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::ConditionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList PipeAligned::providedPorts()
{
  return {
    BT::InputPort<double>("align_ratio", 0.08, "|errX| pipa dianggap tengah garis vertikal"),
    BT::InputPort<int>("min_frames", 4, "Frame sejajar berturut-turut"),
    BT::InputPort<int>("hold_frames", 2, "Tahan true setelah bergeser"),
    BT::InputPort<double>("target_x", 0.0, "Target normalisasi errX pipa (-1..1, -0.20=40/60)"),
    BT::InputPort<bool>("use_saved_yaw", false, "True: cek juga heading lurus terhadap savedYaw"),
    BT::InputPort<double>("yaw_offset_deg", 180.0, "Offset target yaw dari savedYaw (derajat)"),
    BT::InputPort<double>("yaw_tolerance_deg", -1.0, "Toleransi yaw (derajat, <=0: abaikan yaw)"),
    BT::InputPort<double>("max_vel_sway", -1.0, "Batas kecepatan lateral saat aligned (m/s, <=0: abaikan)"),
    BT::InputPort<double>("min_duration_s", 0.0, "Durasi kontinu harus tetap sejajar sebelum SUCCESS (detik, <=0: abaikan)"),
  };
}

BT::NodeStatus PipeAligned::tick()
{
  double align_ratio = 0.08;
  int min_frames = 4;
  int hold_frames = 2;
  double target_x = 0.0;
  bool use_saved_yaw = false;
  double yaw_offset_deg = 180.0;
  double yaw_tolerance_deg = -1.0;
  double max_vel_sway = -1.0;
  double min_duration_s = 0.0;
  getInput("align_ratio", align_ratio);
  getInput("min_frames", min_frames);
  getInput("hold_frames", hold_frames);
  getInput("target_x", target_x);
  getInput("use_saved_yaw", use_saved_yaw);
  getInput("yaw_offset_deg", yaw_offset_deg);
  getInput("yaw_tolerance_deg", yaw_tolerance_deg);
  getInput("max_vel_sway", max_vel_sway);
  getInput("min_duration_s", min_duration_s);

  const auto now = std::chrono::steady_clock::now();
  if (has_last_tick_ && std::chrono::duration<double>(now - last_tick_time_).count() > 2.0) {
    consec_aligned_ = 0;
    in_align_window_ = false;
    lost_grace_ticks_ = 0;
    hold_left_ = 0;
    logged_ = false;
  }
  last_tick_time_ = now;
  has_last_tick_ = true;

  if (max_vel_sway > 0.0) {
    if (const auto p = ctx_->poseXY(); p.has_value()) {
      if (has_prev_pose_) {
        const double dt = std::chrono::duration<double>(now - prev_pose_time_).count();
        if (dt >= 0.02) {
          const double dx = p->x - prev_pose_x_;
          const double dy = p->y - prev_pose_y_;
          const double v_raw = (dx * std::sin(p->yaw) - dy * std::cos(p->yaw)) / dt;
          v_right_est_ = 0.5 * v_right_est_ + 0.5 * clampCmd(v_raw, 0.5);
          prev_pose_x_ = p->x;
          prev_pose_y_ = p->y;
          prev_pose_time_ = now;
        }
      } else {
        prev_pose_x_ = p->x;
        prev_pose_y_ = p->y;
        prev_pose_time_ = now;
        has_prev_pose_ = true;
      }
    }
  }

  const int req_frames = std::max(1, min_frames);
  if (ctx_->pipe.visibleFor(1)) {
    lost_grace_ticks_ = 0;
    if (ctx_->pipe.last_update != last_det_update_) {
      last_det_update_ = ctx_->pipe.last_update;
      const double ex = ctx_->pipe.frame.errX() - target_x;
      const bool x_ok = std::fabs(ex) <= align_ratio;
      bool yaw_ok = true;
      if (use_saved_yaw && yaw_tolerance_deg > 0.0 &&
          ctx_->savedYaw().has_value() && ctx_->yawRad().has_value())
      {
        const double target_yaw = wrapPi(*ctx_->savedYaw() + deg2rad(yaw_offset_deg));
        yaw_ok = std::fabs(wrapPi(target_yaw - *ctx_->yawRad())) <= deg2rad(yaw_tolerance_deg);
      }
      const bool vel_ok =
        (max_vel_sway <= 0.0) || (!has_prev_pose_) || (std::fabs(v_right_est_) <= max_vel_sway);
      if (x_ok && yaw_ok && vel_ok) {
        ++consec_aligned_;
        if (!in_align_window_) {
          in_align_window_ = true;
          align_start_ = now;
        }
      } else {
        consec_aligned_ = 0;
        in_align_window_ = false;
      }
    }
    if (in_align_window_ && max_vel_sway > 0.0 && has_prev_pose_ &&
        std::fabs(v_right_est_) > max_vel_sway)
    {
      consec_aligned_ = 0;
      in_align_window_ = false;
    }
    const double held_s = in_align_window_
      ? std::chrono::duration<double>(now - align_start_).count()
      : 0.0;
    const bool dur_ok = (min_duration_s <= 0.0) || (in_align_window_ && held_s >= min_duration_s);
    if (consec_aligned_ >= req_frames && dur_ok) {
      hold_left_ = hold_frames;
      if (!logged_) {
        logged_ = true;
        RCLCPP_INFO(
          ctx_->node()->get_logger(),
          "PipeAligned: pipa sejajar & heading lurus (errX=%.3f, v_right=%.3f, held=%.2fs, target=%.3f).",
          ctx_->pipe.frame.errX(), v_right_est_, held_s, target_x);
      }
      return BT::NodeStatus::SUCCESS;
    }
    hold_left_ = 0;
    return BT::NodeStatus::FAILURE;
  }

  if (min_duration_s > 0.0) {
    ++lost_grace_ticks_;
    if (lost_grace_ticks_ > 10) {
      consec_aligned_ = 0;
      in_align_window_ = false;
    }
    hold_left_ = 0;
    return BT::NodeStatus::FAILURE;
  }

  consec_aligned_ = 0;
  in_align_window_ = false;
  if (hold_left_ > 0) {
    --hold_left_;
    return BT::NodeStatus::SUCCESS;
  }
  return BT::NodeStatus::FAILURE;
}

}  // namespace banyu_bt
