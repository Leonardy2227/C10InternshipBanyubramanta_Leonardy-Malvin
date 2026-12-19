#include "banyu_bt/motion_nodes.hpp"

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
// Move
// ---------------------------------------------------------------------------
Move::Move(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList Move::providedPorts()
{
  return {
    BT::InputPort<double>("surge", 0.0, "Maju/mundur, -1..1 (+ maju)"),
    BT::InputPort<double>("sway", 0.0, "Geser, -1..1 (+ kanan)"),
    BT::InputPort<double>("heave", 0.0, "Naik/turun, -1..1 (+ naik)"),
    BT::InputPort<double>("yaw", 0.0, "Putar yaw, -1..1 (+ kanan)"),
    BT::InputPort<double>("duration_s", 0.0, "<=0: jalan sampai di-halt"),
    BT::InputPort<bool>("keep_heave_on_exit", false, "True: pertahankan heave saat durasi selesai agar tidak memicu bounce lantai"),
    BT::InputPort<bool>("keep_surge_on_exit", false, "True: pertahankan surge saat durasi selesai (lanjut ke node grip)"),
    BT::InputPort<bool>("hold_yaw", false, "True: jaga heading IMU tetap lurus selama Move"),
    BT::InputPort<double>("hold_yaw_kp", 1.2, "Gain koreksi yaw saat hold_yaw=true"),
    BT::InputPort<bool>("use_saved_yaw", false, "True: kunci ke savedYaw + yaw_offset_deg"),
    BT::InputPort<double>("yaw_offset_deg", 0.0, "Offset derajat dari savedYaw"),
    BT::InputPort<double>("hold_yaw_deadband_deg", 1.5, "Zona mati error yaw (derajat)"),
    BT::InputPort<double>("hold_yaw_min_cmd", 0.09, "Yaw minimum di atas deadzone RC"),
    BT::InputPort<double>("hold_yaw_max_cmd", 0.25, "Saturasi koreksi yaw"),
    BT::InputPort<bool>("hold_lateral", false, "True: kunci garis lurus lateral PD lewat pose"),
    BT::InputPort<double>("lat_kp", 1.8, "Gain P lateral (sway per meter deviasi)"),
    BT::InputPort<double>("lat_kd", 0.9, "Gain D peredam lateral"),
    BT::InputPort<double>("lat_deadband", 0.02, "Deadband posisi lateral (meter)"),
    BT::InputPort<double>("lat_min_cmd", 0.09, "Sway minimum di atas deadzone RC saat koreksi lateral"),
    BT::InputPort<double>("lat_max_cmd", 0.25, "Saturasi koreksi sway lateral"),
    BT::InputPort<bool>("align_pipe", false, "True: jaga pipa tetap di garis tengah selama Move"),
    BT::InputPort<double>("pipe_target_x", 0.0, "Target normalisasi errX pipa (-1..1)"),
    BT::InputPort<double>("pipe_kp_sway", 0.6, "Gain sway koreksi pipa"),
    BT::InputPort<double>("pipe_deadband", 0.02, "Deadband error pipa"),
    BT::InputPort<double>("pipe_min_cmd", 0.09, "Sway minimum koreksi pipa"),
    BT::InputPort<double>("pipe_max_cmd", 0.22, "Saturasi sway koreksi pipa"),
    BT::InputPort<bool>("hold_depth", false, "True: tahan kedalaman tertutup selama Move"),
    BT::InputPort<std::string>("hold_depth_limit", "", "'bottom'/'dock'/'top', atau kosong = depth awal"),
    BT::InputPort<double>("hold_depth_kp", 1.2, "Gain heave tahan kedalaman"),
    BT::InputPort<double>("hold_depth_deadband", 0.015, "Deadband kedalaman (meter)"),
    BT::InputPort<double>("hold_depth_min_cmd", 0.09, "Heave minimum tahan kedalaman"),
    BT::InputPort<double>("hold_depth_max_cmd", 0.22, "Saturasi heave tahan kedalaman"),
    BT::InputPort<bool>("hold_depth_no_up", false, "True: hanya dorong turun (<=0) saat ROV mulai naik, tidak pernah dorong naik"),
    BT::InputPort<bool>("stop_on_stall", false, "True: berhenti SUCCESS bila kecepatan maju mentok (nabrak tembok)"),
    BT::InputPort<double>("stall_vel_thresh", 0.015, "Ambang kecepatan maju mentok (m/s)"),
    BT::InputPort<double>("stall_duration_s", 0.65, "Durasi kontinu mentok sebelum dianggap nabrak (detik)"),
    BT::InputPort<double>("stall_min_elapsed_s", 1.2, "Jeda awal sebelum deteksi stall diaktifkan (detik)"),
  };
}

BT::NodeStatus Move::onStart()
{
  getInput("surge", surge_);
  getInput("sway", sway_);
  getInput("heave", heave_);
  getInput("yaw", yaw_);
  getInput("duration_s", duration_s_);
  getInput("keep_heave_on_exit", keep_heave_on_exit_);
  getInput("keep_surge_on_exit", keep_surge_on_exit_);
  getInput("hold_yaw", hold_yaw_);
  getInput("hold_yaw_kp", hold_yaw_kp_);
  getInput("use_saved_yaw", use_saved_yaw_);
  getInput("yaw_offset_deg", yaw_offset_deg_);
  getInput("hold_yaw_deadband_deg", hold_yaw_deadband_deg_);
  getInput("hold_yaw_min_cmd", hold_yaw_min_cmd_);
  getInput("hold_yaw_max_cmd", hold_yaw_max_cmd_);
  getInput("hold_lateral", hold_lateral_);
  getInput("lat_kp", lat_kp_);
  getInput("lat_kd", lat_kd_);
  getInput("lat_deadband", lat_deadband_);
  getInput("lat_min_cmd", lat_min_cmd_);
  getInput("lat_max_cmd", lat_max_cmd_);
  getInput("align_pipe", align_pipe_);
  getInput("pipe_target_x", pipe_target_x_);
  getInput("pipe_kp_sway", pipe_kp_sway_);
  getInput("pipe_deadband", pipe_deadband_);
  getInput("pipe_min_cmd", pipe_min_cmd_);
  getInput("pipe_max_cmd", pipe_max_cmd_);
  getInput("hold_depth", hold_depth_);
  getInput("hold_depth_limit", hold_depth_limit_);
  getInput("hold_depth_kp", hold_depth_kp_);
  getInput("hold_depth_deadband", hold_depth_deadband_);
  getInput("hold_depth_min_cmd", hold_depth_min_cmd_);
  getInput("hold_depth_max_cmd", hold_depth_max_cmd_);
  getInput("hold_depth_no_up", hold_depth_no_up_);
  getInput("stop_on_stall", stop_on_stall_);
  getInput("stall_vel_thresh", stall_vel_thresh_);
  getInput("stall_duration_s", stall_duration_s_);
  getInput("stall_min_elapsed_s", stall_min_elapsed_s_);

  hold_yaw_active_ = false;
  if (hold_yaw_) {
    if (use_saved_yaw_ && ctx_->savedYaw().has_value()) {
      hold_yaw_target_ = wrapPi(*ctx_->savedYaw() + deg2rad(yaw_offset_deg_));
      hold_yaw_active_ = true;
    } else {
      const auto y = ctx_->yawRad();
      if (y.has_value()) {
        hold_yaw_target_ = *y;
        hold_yaw_active_ = true;
      }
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

  hold_lat_active_ = false;
  has_prev_lat_ = false;
  if (hold_lateral_ && !align_pipe_) {
    const auto p = ctx_->poseXY();
    if (p.has_value()) {
      lat_x0_ = p->x;
      lat_y0_ = p->y;
      lat_yaw0_ = p->yaw;
      hold_lat_active_ = true;
    }
  }

  has_prev_stall_pose_ = false;
  in_stall_window_ = false;
  v_fwd_est_ = 0.0;

  start_ = std::chrono::steady_clock::now();
  const double init_heave = hold_depth_active_
    ? depthHoldControlCmd(
        *ctx_, hold_depth_target_, hold_depth_kp_,
        hold_depth_deadband_, hold_depth_min_cmd_, hold_depth_max_cmd_, hold_depth_no_up_)
    : heave_;
  ctx_->publishCmd(surge_, sway_, init_heave, hold_yaw_active_ ? 0.0 : yaw_);
  return BT::NodeStatus::RUNNING;
}

BT::NodeStatus Move::onRunning()
{
  const double heave_cmd = hold_depth_active_
    ? depthHoldControlCmd(
        *ctx_, hold_depth_target_, hold_depth_kp_,
        hold_depth_deadband_, hold_depth_min_cmd_, hold_depth_max_cmd_, hold_depth_no_up_)
    : heave_;
  if (hold_depth_active_ && ctx_->depth().has_value()) {
    RCLCPP_INFO_THROTTLE(
      ctx_->node()->get_logger(), *ctx_->node()->get_clock(), 500,
      "Move[%s] hold_depth: depth=%.3f target=%.3f -> heave=%.3f",
      name().c_str(), *ctx_->depth(), hold_depth_target_, heave_cmd);
  }

  if (duration_s_ > 0.0 && elapsedS(start_) >= duration_s_) {
    const double exit_surge = keep_surge_on_exit_ ? surge_ : 0.0;
    const double exit_heave = keep_heave_on_exit_ ? heave_cmd : 0.0;
    if (exit_surge != 0.0 || exit_heave != 0.0) {
      ctx_->publishCmd(exit_surge, 0.0, exit_heave, 0.0);
    } else {
      ctx_->publishZero();
    }
    return BT::NodeStatus::SUCCESS;
  }

  if (stop_on_stall_) {
    const auto now = std::chrono::steady_clock::now();
    if (const auto p = ctx_->poseXY(); p.has_value()) {
      if (has_prev_stall_pose_) {
        const double dt = std::chrono::duration<double>(now - stall_prev_time_).count();
        if (dt >= 0.05) {
          const double dx = p->x - stall_prev_x_;
          const double dy = p->y - stall_prev_y_;
          const double v_fwd_raw = (dx * std::cos(p->yaw) + dy * std::sin(p->yaw)) / dt;
          v_fwd_est_ = 0.5 * v_fwd_est_ + 0.5 * clampCmd(v_fwd_raw, 0.8);
          stall_prev_x_ = p->x;
          stall_prev_y_ = p->y;
          stall_prev_time_ = now;
        }
      } else {
        stall_prev_x_ = p->x;
        stall_prev_y_ = p->y;
        stall_prev_time_ = now;
        has_prev_stall_pose_ = true;
      }

      if (elapsedS(start_) >= stall_min_elapsed_s_ && has_prev_stall_pose_) {
        const double v_along = (surge_ >= 0.0) ? v_fwd_est_ : -v_fwd_est_;
        if (v_along <= stall_vel_thresh_) {
          if (!in_stall_window_) {
            in_stall_window_ = true;
            stall_start_ = now;
          } else if (elapsedS(stall_start_) >= stall_duration_s_) {
            RCLCPP_INFO(
              ctx_->node()->get_logger(),
              "Move[%s]: stall/mentok terdeteksi (v_fwd=%.3f m/s, t=%.2f s).",
              name().c_str(), v_fwd_est_, elapsedS(start_));
            ctx_->publishZero();
            return BT::NodeStatus::SUCCESS;
          }
        } else {
          in_stall_window_ = false;
        }
      }
    }
  }

  double sway_cmd = sway_;
  if (align_pipe_) {
    sway_cmd = pipeAlignSwayCmd(
      *ctx_, pipe_target_x_, pipe_kp_sway_, pipe_deadband_, pipe_min_cmd_, pipe_max_cmd_);
  } else if (hold_lat_active_) {
    const auto p = ctx_->poseXY();
    if (p.has_value()) {
      const double dx = p->x - lat_x0_;
      const double dy = p->y - lat_y0_;
      // Proyeksi ke sumbu +Y bodi awal (+ = melenceng ke kiri -> +sway dorong ke kanan).
      const double lat_left = -dx * std::sin(lat_yaw0_) + dy * std::cos(lat_yaw0_);
      const auto now = std::chrono::steady_clock::now();
      double d_lat = 0.0;
      if (has_prev_lat_) {
        const double dt = std::chrono::duration<double>(now - prev_lat_time_).count();
        if (dt >= 0.01) {
          d_lat = (lat_left - prev_lat_err_) / dt;
          prev_lat_err_ = lat_left;
          prev_lat_time_ = now;
        }
      } else {
        prev_lat_err_ = lat_left;
        prev_lat_time_ = now;
        has_prev_lat_ = true;
      }

      if (std::fabs(lat_left) <= lat_deadband_ && std::fabs(d_lat) <= 0.02) {
        sway_cmd = 0.0;
      } else {
        double raw = lat_kp_ * lat_left + lat_kd_ * d_lat;
        if (lat_min_cmd_ > 0.0 && std::fabs(lat_left) > lat_deadband_ &&
            std::fabs(raw) < lat_min_cmd_)
        {
          raw = std::copysign(lat_min_cmd_, raw);
        }
        sway_cmd = clampCmd(raw, lat_max_cmd_);
      }
    }
  }

  double yaw_cmd = yaw_;
  if (hold_yaw_active_) {
    const auto y = ctx_->yawRad();
    if (y.has_value()) {
      yaw_cmd = yawHoldControlCmd(
        hold_yaw_target_, *y, hold_yaw_kp_,
        deg2rad(hold_yaw_deadband_deg_), hold_yaw_min_cmd_, hold_yaw_max_cmd_);
    } else {
      yaw_cmd = 0.0;
    }
  }
  ctx_->publishCmd(surge_, sway_cmd, heave_cmd, yaw_cmd);
  return BT::NodeStatus::RUNNING;
}

void Move::onHalted()
{
  const double exit_surge = keep_surge_on_exit_ ? surge_ : 0.0;
  double exit_heave = 0.0;
  if (keep_heave_on_exit_) {
    exit_heave = hold_depth_active_
      ? depthHoldControlCmd(
          *ctx_, hold_depth_target_, hold_depth_kp_,
          hold_depth_deadband_, hold_depth_min_cmd_, hold_depth_max_cmd_, hold_depth_no_up_)
      : heave_;
  }
  if (exit_surge != 0.0 || exit_heave != 0.0) {
    ctx_->publishCmd(exit_surge, 0.0, exit_heave, 0.0);
    return;
  }
  ctx_->publishZero();
}

// ---------------------------------------------------------------------------
// RotateYaw
// ---------------------------------------------------------------------------
RotateYaw::RotateYaw(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList RotateYaw::providedPorts()
{
  return {
    BT::InputPort<double>("delta_deg", 180.0, "Rotasi relatif (+ = kiri/CCW)"),
    BT::InputPort<double>("tolerance_deg", 5.0, "Toleransi berhenti (derajat)"),
    BT::InputPort<double>("kp", 1.5, "Gain proporsional"),
    BT::InputPort<double>("max_cmd", 0.35, "Saturasi angular.z"),
    BT::InputPort<double>("min_cmd", 0.0, "Perintah yaw minimum di atas deadzone RC"),
  };
}

BT::NodeStatus RotateYaw::onStart()
{
  getInput("delta_deg", delta_deg_);
  getInput("tolerance_deg", tolerance_deg_);
  getInput("kp", kp_);
  getInput("max_cmd", max_cmd_);
  getInput("min_cmd", min_cmd_);

  const auto yaw = ctx_->yawRad();
  if (!yaw.has_value()) {
    RCLCPP_ERROR(ctx_->node()->get_logger(), "RotateYaw: belum ada data yaw dari IMU.");
    return BT::NodeStatus::FAILURE;
  }
  start_yaw_ = *yaw;
  target_yaw_ = wrapPi(start_yaw_ + deg2rad(delta_deg_));
  RCLCPP_INFO(
    ctx_->node()->get_logger(), "RotateYaw: %.1f deg (%.1f -> %.1f deg)",
    delta_deg_, rad2deg(start_yaw_), rad2deg(target_yaw_));
  return BT::NodeStatus::RUNNING;
}

BT::NodeStatus RotateYaw::onRunning()
{
  const auto yaw = ctx_->yawRad();
  if (!yaw.has_value()) {
    RCLCPP_ERROR(ctx_->node()->get_logger(), "RotateYaw: data yaw hilang.");
    ctx_->publishZero();
    return BT::NodeStatus::FAILURE;
  }

  const double err = wrapPi(target_yaw_ - *yaw);
  if (std::fabs(err) <= deg2rad(tolerance_deg_)) {
    ctx_->publishZero();
    RCLCPP_INFO(
      ctx_->node()->get_logger(), "RotateYaw: selesai (error %.1f deg)", rad2deg(err));
    return BT::NodeStatus::SUCCESS;
  }

  // Konvensi angular.z > 0 = putar kanan, sedangkan err > 0 butuh putar kiri.
  double cmd = -kp_ * err;
  if (min_cmd_ > 0.0 && std::fabs(cmd) < min_cmd_) {
    cmd = std::copysign(min_cmd_, cmd);
  }
  cmd = clampCmd(cmd, max_cmd_);
  ctx_->publishCmd(0.0, 0.0, 0.0, cmd);
  return BT::NodeStatus::RUNNING;
}

void RotateYaw::onHalted()
{
  ctx_->publishZero();
}

// ---------------------------------------------------------------------------
// TrackQR
// ---------------------------------------------------------------------------
TrackQR::TrackQR(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList TrackQR::providedPorts()
{
  return {
    BT::InputPort<double>("kp_sway", 0.8, "Gain sway dari error_x"),
    BT::InputPort<double>("kp_yaw", 0.4, "Gain yaw dari error_x"),
    BT::InputPort<double>("kp_surge", 0.0, "Gain surge dari error_y"),
    BT::InputPort<double>("target_x", 0.0, "Target normalisasi errX (-1..1)"),
    BT::InputPort<double>("target_y", 0.0, "Target normalisasi errY (-1..1)"),
    BT::InputPort<double>("heave", 0.0, "Heave feed-forward konstan"),
    BT::InputPort<double>("max_cmd", 0.4, "Saturasi perintah"),
    BT::InputPort<double>("min_cmd", 0.0, "Perintah minimum surge/sway di atas deadzone RC"),
    BT::InputPort<double>("deadband", 0.03, "Zona mati error |e| <= deadband -> 0"),
    BT::InputPort<int>("lost_frames", 8, "Gagal setelah hilang N frame"),
    BT::InputPort<bool>("stop_at_bottom", false, "Hentikan heave turun saat di dasar"),
    BT::InputPort<bool>("hold_saved_yaw", false, "True: kunci yaw ke savedYaw + yaw_offset_deg"),
    BT::InputPort<double>("yaw_offset_deg", 180.0, "Offset derajat dari savedYaw"),
    BT::InputPort<double>("hold_yaw_kp", 0.9, "Gain pelurusan yaw"),
    BT::InputPort<double>("hold_yaw_deadband_deg", 1.5, "Zona mati error yaw (derajat)"),
    BT::InputPort<double>("hold_yaw_min_cmd", 0.085, "Yaw minimum di atas deadzone RC"),
    BT::InputPort<double>("hold_yaw_max_cmd", 0.15, "Saturasi koreksi yaw"),
    BT::InputPort<double>("kd_sway", 0.0, "Gain redaman kecepatan geser (pose) untuk mode slowmo"),
    BT::InputPort<double>("max_vel_sway", 0.0, "Batas kecepatan geser menuju target (m/s, 0=nonaktif)"),
    BT::InputPort<bool>("search_on_lost", false, "Geser pelan ke arah terakhir QR terlihat saat hilang"),
    BT::InputPort<double>("search_cmd", 0.095, "Besar perintah sway pencarian saat QR hilang"),
  };
}

BT::NodeStatus TrackQR::onStart()
{
  getInput("kp_sway", kp_sway_);
  getInput("kp_yaw", kp_yaw_);
  getInput("kp_surge", kp_surge_);
  getInput("target_x", target_x_);
  getInput("target_y", target_y_);
  getInput("heave", heave_);
  getInput("max_cmd", max_cmd_);
  getInput("min_cmd", min_cmd_);
  getInput("deadband", deadband_);
  getInput("lost_frames", lost_frames_);
  getInput("stop_at_bottom", stop_at_bottom_);
  getInput("hold_saved_yaw", hold_saved_yaw_);
  getInput("yaw_offset_deg", yaw_offset_deg_);
  getInput("hold_yaw_kp", hold_yaw_kp_);
  getInput("hold_yaw_deadband_deg", hold_yaw_deadband_deg_);
  getInput("hold_yaw_min_cmd", hold_yaw_min_cmd_);
  getInput("hold_yaw_max_cmd", hold_yaw_max_cmd_);
  getInput("kd_sway", kd_sway_);
  getInput("max_vel_sway", max_vel_sway_);
  getInput("search_on_lost", search_on_lost_);
  getInput("search_cmd", search_cmd_);
  search_dir_ = (ctx_->qr.has_last_visible && ctx_->qr.last_visible_err_x < 0.0) ? -1.0 : 1.0;
  has_prev_pose_ = false;
  v_right_est_ = 0.0;
  local_lost_ticks_ = 0;

  hold_yaw_active_ = false;
  if (hold_saved_yaw_) {
    if (ctx_->savedYaw().has_value()) {
      hold_yaw_target_ = wrapPi(*ctx_->savedYaw() + deg2rad(yaw_offset_deg_));
      hold_yaw_active_ = true;
    } else if (ctx_->yawRad().has_value()) {
      hold_yaw_target_ = *ctx_->yawRad();
      hold_yaw_active_ = true;
    }
  }
  RCLCPP_INFO(
    ctx_->node()->get_logger(),
    "TrackQR: mulai docking QR (target_x=%.3f, kp_sway=%.2f, kd_sway=%.2f, max_vel=%.3f, kp_surge=%.2f).",
    target_x_, kp_sway_, kd_sway_, max_vel_sway_, kp_surge_);
  ctx_->publishZero();
  return BT::NodeStatus::RUNNING;
}

BT::NodeStatus TrackQR::onRunning()
{
  const auto & det = ctx_->qr;
  if (!det.visibleFor(1)) {
    ++local_lost_ticks_;
    if (local_lost_ticks_ >= std::max(1, lost_frames_)) {
      ctx_->publishZero();
      RCLCPP_WARN(
        ctx_->node()->get_logger(),
        "TrackQR: QR tidak tampak selama %d tick, menyerah.", local_lost_ticks_);
      return BT::NodeStatus::FAILURE;
    }
    double yaw = 0.0;
    if (hold_yaw_active_) {
      const auto y = ctx_->yawRad();
      if (y.has_value()) {
        yaw = yawHoldControlCmd(
          hold_yaw_target_, *y, hold_yaw_kp_,
          deg2rad(hold_yaw_deadband_deg_), hold_yaw_min_cmd_, hold_yaw_max_cmd_);
      }
    }
    if (!search_on_lost_ || local_lost_ticks_ < 20) {
      ctx_->publishCmd(0.0, 0.0, 0.0, yaw);
      return BT::NodeStatus::RUNNING;
    }
    double sway = 0.0;
    double surge = 0.0;
    if (local_lost_ticks_ < 55) {
      sway = 0.0;
      surge = clampCmd(search_cmd_, max_cmd_);
    } else if (local_lost_ticks_ < 90) {
      sway = search_dir_ * ctx_->params().qr_sway_sign * clampCmd(search_cmd_, max_cmd_);
      surge = 0.0;
    } else {
      sway = -search_dir_ * ctx_->params().qr_sway_sign * clampCmd(search_cmd_, max_cmd_);
      surge = 0.09;
    }
    RCLCPP_INFO_THROTTLE(
      ctx_->node()->get_logger(), *ctx_->node()->get_clock(), 1000,
      "TrackQR: mencari QR (lost=%d tick) -> sway=%.3f surge=%.3f",
      local_lost_ticks_, sway, surge);
    ctx_->publishCmd(surge, sway, 0.0, yaw);
    return BT::NodeStatus::RUNNING;
  }
  local_lost_ticks_ = 0;

  const double ex = det.frame.errX() - target_x_;
  if (std::fabs(ex) > 0.02) {
    search_dir_ = (ex >= 0.0) ? 1.0 : -1.0;
  }
  const double ey = det.frame.errY() - target_y_;
  const double surge = axisControlCmd(
    ey, kp_surge_, ctx_->params().qr_surge_sign, deadband_, min_cmd_, max_cmd_);

  if (const auto p = ctx_->poseXY(); p.has_value()) {
    const auto now = std::chrono::steady_clock::now();
    if (has_prev_pose_) {
      const double dt = std::chrono::duration<double>(now - prev_pose_time_).count();
      if (dt >= 0.02) {
        const double dx = p->x - prev_pose_x_;
        const double dy = p->y - prev_pose_y_;
        // Sumbu +Y bodi adalah kiri (+sway = kanan = -Y bodi).
        const double v_raw = (dx * std::sin(p->yaw) - dy * std::cos(p->yaw)) / dt;
        const double v_clamped = clampCmd(v_raw, 0.5);
        v_right_est_ = 0.5 * v_right_est_ + 0.5 * v_clamped;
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

  double sway = 0.0;
  if (kd_sway_ > 0.0 || max_vel_sway_ > 0.0) {
    const double dir_err = ex * ctx_->params().qr_sway_sign;
    const double vel_toward = (dir_err >= 0.0) ? v_right_est_ : -v_right_est_;
    if (std::fabs(ex) <= deadband_) {
      if (kd_sway_ > 0.0 && std::fabs(v_right_est_) > 0.026) {
        double brake = -kd_sway_ * v_right_est_;
        if (min_cmd_ > 0.0 && std::fabs(brake) < min_cmd_) {
          brake = std::copysign(min_cmd_, brake);
        }
        sway = clampCmd(brake, max_cmd_);
      }
    } else if (max_vel_sway_ > 0.0 && vel_toward >= max_vel_sway_) {
      if (kd_sway_ > 0.0 && vel_toward >= max_vel_sway_ * 1.8) {
        double brake = -kd_sway_ * v_right_est_;
        if (min_cmd_ > 0.0 && std::fabs(brake) < min_cmd_) {
          brake = std::copysign(min_cmd_, brake);
        }
        sway = clampCmd(brake, max_cmd_);
      }
    } else {
      double raw = kp_sway_ * dir_err - kd_sway_ * v_right_est_;
      if (raw * dir_err > 0.0) {
        if (min_cmd_ > 0.0 && std::fabs(raw) < min_cmd_) {
          raw = std::copysign(min_cmd_, raw);
        }
        sway = clampCmd(raw, max_cmd_);
      }
    }
  } else {
    sway = axisControlCmd(
      ex, kp_sway_, ctx_->params().qr_sway_sign, deadband_, min_cmd_, max_cmd_);
  }

  RCLCPP_INFO_THROTTLE(
    ctx_->node()->get_logger(), *ctx_->node()->get_clock(), 500,
    "TrackQR: errX=%.3f v_right=%.3f -> sway=%.3f", ex, v_right_est_, sway);
  double yaw = 0.0;
  if (hold_yaw_active_) {
    const auto y = ctx_->yawRad();
    if (y.has_value()) {
      yaw = yawHoldControlCmd(
        hold_yaw_target_, *y, hold_yaw_kp_,
        deg2rad(hold_yaw_deadband_deg_), hold_yaw_min_cmd_, hold_yaw_max_cmd_);
    }
  } else if (kp_yaw_ > 0.0 && std::fabs(ex) > deadband_) {
    yaw = clampCmd(kp_yaw_ * ex * ctx_->params().qr_yaw_sign, max_cmd_);
  }
  double heave = clampCmd(heave_, max_cmd_);
  if (stop_at_bottom_ && heave < 0.0) {
    const auto depth = ctx_->depth();
    if (depth.has_value() && *depth <= ctx_->params().depth_bottom + 0.02) {
      RCLCPP_INFO_THROTTLE(
        ctx_->node()->get_logger(), *ctx_->node()->get_clock(), 2000,
        "TrackQR: sudah di dasar (%.3f m), berhenti turun.", *depth);
      heave = 0.0;
    }
  }
  ctx_->publishCmd(surge, sway, heave, yaw);
  return BT::NodeStatus::RUNNING;
}

void TrackQR::onHalted()
{
  ctx_->publishZero();
}

// ---------------------------------------------------------------------------
// ForwardOnLine
// ---------------------------------------------------------------------------
ForwardOnLine::ForwardOnLine(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList ForwardOnLine::providedPorts()
{
  return {
    BT::InputPort<double>("surge", 0.15, "Kecepatan maju, -1..1"),
    BT::InputPort<double>("kp_sway", 0.6, "Gain sway dari error_x"),
    BT::InputPort<double>("kp_yaw", 0.3, "Gain yaw dari error_x"),
    BT::InputPort<double>("max_cmd", 0.4, "Saturasi sway/yaw"),
  };
}

BT::NodeStatus ForwardOnLine::onStart()
{
  getInput("surge", surge_);
  getInput("kp_sway", kp_sway_);
  getInput("kp_yaw", kp_yaw_);
  getInput("max_cmd", max_cmd_);
  return BT::NodeStatus::RUNNING;
}

BT::NodeStatus ForwardOnLine::onRunning()
{
  double sway = 0.0;
  double yaw = 0.0;
  if (ctx_->qr.visibleFor(1)) {
    const double ex = ctx_->qr.frame.errX();
    sway = clampCmd(kp_sway_ * ex * ctx_->params().qr_sway_sign, max_cmd_);
    yaw = clampCmd(kp_yaw_ * ex * ctx_->params().qr_yaw_sign, max_cmd_);
  }
  // Tetap maju saat QR hilang; node QRGone yang mengakhiri tahap ini.
  ctx_->publishCmd(surge_, sway, 0.0, yaw);
  return BT::NodeStatus::RUNNING;
}

void ForwardOnLine::onHalted()
{
  ctx_->publishZero();
}

// ---------------------------------------------------------------------------
// AlignPipe
// ---------------------------------------------------------------------------
AlignPipe::AlignPipe(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList AlignPipe::providedPorts()
{
  return {
    BT::InputPort<double>("kp_sway", 0.7, "Gain sway dari error_x pipa"),
    BT::InputPort<double>("kp_yaw", 0.0, "Gain yaw dari error_x pipa"),
    BT::InputPort<double>("max_cmd", 0.30, "Saturasi perintah"),
    BT::InputPort<double>("min_cmd", 0.09, "Perintah minimum di atas deadzone RC"),
    BT::InputPort<double>("deadband", 0.03, "Zona mati error |e| <= deadband -> 0"),
    BT::InputPort<int>("lost_frames", 25, "Gagal setelah hilang N frame"),
    BT::InputPort<double>("target_x", 0.0, "Target normalisasi errX pipa (-1..1, -0.20=40/60)"),
    BT::InputPort<bool>("hold_saved_yaw", false, "True: luruskan yaw ke savedYaw + yaw_offset_deg"),
    BT::InputPort<double>("yaw_offset_deg", 180.0, "Offset derajat dari savedYaw"),
    BT::InputPort<double>("hold_yaw_kp", 1.4, "Gain pelurusan yaw"),
    BT::InputPort<double>("hold_yaw_deadband_deg", 1.5, "Zona mati error yaw (derajat)"),
    BT::InputPort<double>("hold_yaw_min_cmd", 0.09, "Yaw minimum di atas deadzone RC"),
    BT::InputPort<double>("hold_yaw_max_cmd", 0.25, "Saturasi koreksi yaw"),
    BT::InputPort<double>("heave", 0.0, "Heave konstan selama AlignPipe (mis. tahan lantai)"),
    BT::InputPort<double>("kd_sway", 0.0, "Gain D peredam kecepatan sway"),
    BT::InputPort<double>("max_vel_sway", 0.0, "Batas kecepatan sway (m/s, <=0: tanpa batas)"),
    BT::InputPort<bool>("hold_depth", false, "True: tahan kedalaman tertutup selama AlignPipe"),
    BT::InputPort<std::string>("hold_depth_limit", "", "'bottom'/'dock'/'top'/'release', atau kosong = depth awal"),
    BT::InputPort<double>("hold_depth_kp", 1.2, "Gain heave tahan kedalaman"),
    BT::InputPort<double>("hold_depth_deadband", 0.015, "Deadband kedalaman (meter)"),
    BT::InputPort<double>("hold_depth_min_cmd", 0.09, "Heave minimum tahan kedalaman"),
    BT::InputPort<double>("hold_depth_max_cmd", 0.22, "Saturasi heave tahan kedalaman"),
  };
}

BT::NodeStatus AlignPipe::onStart()
{
  getInput("kp_sway", kp_sway_);
  getInput("kp_yaw", kp_yaw_);
  getInput("max_cmd", max_cmd_);
  getInput("min_cmd", min_cmd_);
  getInput("deadband", deadband_);
  getInput("lost_frames", lost_frames_);
  getInput("target_x", target_x_);
  getInput("hold_saved_yaw", hold_saved_yaw_);
  getInput("yaw_offset_deg", yaw_offset_deg_);
  getInput("hold_yaw_kp", hold_yaw_kp_);
  getInput("hold_yaw_deadband_deg", hold_yaw_deadband_deg_);
  getInput("hold_yaw_min_cmd", hold_yaw_min_cmd_);
  getInput("hold_yaw_max_cmd", hold_yaw_max_cmd_);
  getInput("heave", heave_);
  getInput("kd_sway", kd_sway_);
  getInput("max_vel_sway", max_vel_sway_);
  getInput("hold_depth", hold_depth_);
  getInput("hold_depth_limit", hold_depth_limit_);
  getInput("hold_depth_kp", hold_depth_kp_);
  getInput("hold_depth_deadband", hold_depth_deadband_);
  getInput("hold_depth_min_cmd", hold_depth_min_cmd_);
  getInput("hold_depth_max_cmd", hold_depth_max_cmd_);
  local_lost_ticks_ = 0;
  has_prev_pose_ = false;
  v_right_est_ = 0.0;

  hold_yaw_active_ = false;
  if (hold_saved_yaw_) {
    if (ctx_->savedYaw().has_value()) {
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
  const double init_heave = hold_depth_active_
    ? depthHoldControlCmd(
        *ctx_, hold_depth_target_, hold_depth_kp_,
        hold_depth_deadband_, hold_depth_min_cmd_, hold_depth_max_cmd_)
    : heave_;
  if (init_heave != 0.0) {
    ctx_->publishCmd(0.0, 0.0, init_heave, 0.0);
  } else {
    ctx_->publishZero();
  }
  return BT::NodeStatus::RUNNING;
}

BT::NodeStatus AlignPipe::onRunning()
{
  const double heave_cmd = hold_depth_active_
    ? depthHoldControlCmd(
        *ctx_, hold_depth_target_, hold_depth_kp_,
        hold_depth_deadband_, hold_depth_min_cmd_, hold_depth_max_cmd_)
    : heave_;
  const auto & det = ctx_->pipe;
  if (!det.visibleFor(1)) {
    ++local_lost_ticks_;
    if (local_lost_ticks_ >= std::max(1, lost_frames_)) {
      ctx_->publishZero();
      RCLCPP_WARN(
        ctx_->node()->get_logger(),
        "AlignPipe: pipa hilang/tidak ada data (%d tick), menyerah.",
        local_lost_ticks_);
      return BT::NodeStatus::FAILURE;
    }
    if (heave_cmd != 0.0) {
      ctx_->publishCmd(0.0, 0.0, heave_cmd, 0.0);
    } else {
      ctx_->publishZero();
    }
    return BT::NodeStatus::RUNNING;
  }
  local_lost_ticks_ = 0;

  if (kd_sway_ > 0.0 || max_vel_sway_ > 0.0) {
    if (const auto p = ctx_->poseXY(); p.has_value()) {
      const auto now = std::chrono::steady_clock::now();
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

  const double ex = det.frame.errX() - target_x_;
  double sway = 0.0;
  if (kp_sway_ > 0.0 && (kd_sway_ > 0.0 || max_vel_sway_ > 0.0)) {
    const double dir_err = ex * ctx_->params().pipe_sway_sign;
    const double vel_toward = (dir_err >= 0.0) ? v_right_est_ : -v_right_est_;
    if (std::fabs(ex) <= deadband_) {
      if (kd_sway_ > 0.0 && std::fabs(v_right_est_) > 0.026) {
        double brake = -kd_sway_ * v_right_est_;
        if (min_cmd_ > 0.0 && std::fabs(brake) < min_cmd_) {
          brake = std::copysign(min_cmd_, brake);
        }
        sway = clampCmd(brake, max_cmd_);
      }
    } else if (max_vel_sway_ > 0.0 && vel_toward >= max_vel_sway_) {
      if (kd_sway_ > 0.0 && vel_toward >= max_vel_sway_ * 1.8) {
        double brake = -kd_sway_ * v_right_est_;
        if (min_cmd_ > 0.0 && std::fabs(brake) < min_cmd_) {
          brake = std::copysign(min_cmd_, brake);
        }
        sway = clampCmd(brake, max_cmd_);
      }
    } else {
      double raw = kp_sway_ * dir_err - kd_sway_ * v_right_est_;
      if (raw * dir_err > 0.0) {
        if (min_cmd_ > 0.0 && std::fabs(raw) < min_cmd_) {
          raw = std::copysign(min_cmd_, raw);
        }
        sway = clampCmd(raw, max_cmd_);
      }
    }
  } else {
    sway = axisControlCmd(
      ex, kp_sway_, ctx_->params().pipe_sway_sign, deadband_, min_cmd_, max_cmd_);
  }

  double yaw = 0.0;
  if (hold_yaw_active_) {
    const auto y = ctx_->yawRad();
    if (y.has_value()) {
      yaw = yawHoldControlCmd(
        hold_yaw_target_, *y, hold_yaw_kp_,
        deg2rad(hold_yaw_deadband_deg_), hold_yaw_min_cmd_, hold_yaw_max_cmd_);
    }
  } else if (kp_yaw_ > 0.0) {
    yaw = axisControlCmd(
      ex, kp_yaw_, ctx_->params().pipe_yaw_sign, deadband_, min_cmd_, max_cmd_);
  }
  ctx_->publishCmd(0.0, sway, heave_cmd, yaw);
  return BT::NodeStatus::RUNNING;
}

void AlignPipe::onHalted()
{
  if (hold_depth_active_) {
    const double exit_heave = depthHoldControlCmd(
      *ctx_, hold_depth_target_, hold_depth_kp_,
      hold_depth_deadband_, hold_depth_min_cmd_, hold_depth_max_cmd_);
    ctx_->publishCmd(0.0, 0.0, exit_heave, 0.0);
  } else if (heave_ != 0.0) {
    ctx_->publishCmd(0.0, 0.0, heave_, 0.0);
  } else {
    ctx_->publishZero();
  }
}

// ---------------------------------------------------------------------------
// Stop
// ---------------------------------------------------------------------------
Stop::Stop(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList Stop::providedPorts()
{
  return {
    BT::InputPort<double>("hold_s", 0.2, "Lama menahan nol sebelum SUCCESS"),
    BT::InputPort<double>("heave", 0.0, "Heave konstan saat berhenti (mis. tahan lantai)"),
  };
}

BT::NodeStatus Stop::onStart()
{
  getInput("hold_s", hold_s_);
  getInput("heave", heave_);
  start_ = std::chrono::steady_clock::now();
  ctx_->publishCmd(0.0, 0.0, heave_, 0.0);
  if (hold_s_ <= 0.0) {
    return BT::NodeStatus::SUCCESS;
  }
  return BT::NodeStatus::RUNNING;
}

BT::NodeStatus Stop::onRunning()
{
  if (elapsedS(start_) >= hold_s_) {
    ctx_->publishCmd(0.0, 0.0, heave_, 0.0);
    return BT::NodeStatus::SUCCESS;
  }
  ctx_->publishCmd(0.0, 0.0, heave_, 0.0);
  return BT::NodeStatus::RUNNING;
}

void Stop::onHalted()
{
  ctx_->publishZero();
}

// ---------------------------------------------------------------------------
// SaveYaw
// ---------------------------------------------------------------------------
SaveYaw::SaveYaw(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::SyncActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList SaveYaw::providedPorts()
{
  return {};
}

BT::NodeStatus SaveYaw::tick()
{
  if (!ctx_->saveYaw()) {
    RCLCPP_ERROR(ctx_->node()->get_logger(), "SaveYaw: belum ada data yaw dari IMU.");
    return BT::NodeStatus::FAILURE;
  }
  RCLCPP_INFO(
    ctx_->node()->get_logger(), "SaveYaw: heading awal disimpan = %.1f deg",
    rad2deg(*ctx_->savedYaw()));
  return BT::NodeStatus::SUCCESS;
}

// ---------------------------------------------------------------------------
// GoToSavedYaw
// ---------------------------------------------------------------------------
GoToSavedYaw::GoToSavedYaw(
  const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx)
: BT::StatefulActionNode(name, config), ctx_(std::move(ctx))
{
}

BT::PortsList GoToSavedYaw::providedPorts()
{
  return {
    BT::InputPort<double>("offset_deg", 180.0, "Offset target yaw dari savedYaw (derajat)"),
    BT::InputPort<double>("tolerance_deg", 2.0, "Toleransi berhenti (derajat)"),
    BT::InputPort<double>("kp", 1.4, "Gain proporsional yaw"),
    BT::InputPort<double>("max_cmd", 0.25, "Saturasi angular.z"),
    BT::InputPort<double>("min_cmd", 0.09, "Perintah yaw minimum di atas deadzone RC"),
    BT::InputPort<int>("settle_frames", 6, "Jumlah tick berturut-turut dalam toleransi"),
  };
}

BT::NodeStatus GoToSavedYaw::onStart()
{
  getInput("offset_deg", offset_deg_);
  getInput("tolerance_deg", tolerance_deg_);
  getInput("kp", kp_);
  getInput("max_cmd", max_cmd_);
  getInput("min_cmd", min_cmd_);
  getInput("settle_frames", settle_frames_);

  settled_ticks_ = 0;
  active_ = false;

  const auto saved = ctx_->savedYaw();
  if (!saved.has_value()) {
    RCLCPP_WARN(
      ctx_->node()->get_logger(), "GoToSavedYaw: belum ada yaw tersimpan, lewati.");
    return BT::NodeStatus::SUCCESS;
  }
  const auto yaw = ctx_->yawRad();
  if (!yaw.has_value()) {
    RCLCPP_ERROR(ctx_->node()->get_logger(), "GoToSavedYaw: belum ada data yaw dari IMU.");
    return BT::NodeStatus::FAILURE;
  }

  target_yaw_ = wrapPi(*saved + deg2rad(offset_deg_));
  active_ = true;
  RCLCPP_INFO(
    ctx_->node()->get_logger(), "GoToSavedYaw: %.1f -> %.1f deg (offset %.1f deg)",
    rad2deg(*yaw), rad2deg(target_yaw_), offset_deg_);
  return BT::NodeStatus::RUNNING;
}

BT::NodeStatus GoToSavedYaw::onRunning()
{
  if (!active_) {
    return BT::NodeStatus::SUCCESS;
  }
  const auto yaw = ctx_->yawRad();
  if (!yaw.has_value()) {
    RCLCPP_ERROR(ctx_->node()->get_logger(), "GoToSavedYaw: data yaw hilang.");
    ctx_->publishZero();
    return BT::NodeStatus::FAILURE;
  }

  const double err = wrapPi(target_yaw_ - *yaw);
  if (std::fabs(err) <= deg2rad(tolerance_deg_)) {
    ctx_->publishZero();
    ++settled_ticks_;
    if (settled_ticks_ >= std::max(1, settle_frames_)) {
      RCLCPP_INFO(
        ctx_->node()->get_logger(), "GoToSavedYaw: selesai (error %.1f deg)", rad2deg(err));
      return BT::NodeStatus::SUCCESS;
    }
    return BT::NodeStatus::RUNNING;
  }

  settled_ticks_ = 0;
  const double cmd = yawHoldControlCmd(target_yaw_, *yaw, kp_, 0.0, min_cmd_, max_cmd_);
  ctx_->publishCmd(0.0, 0.0, 0.0, cmd);
  return BT::NodeStatus::RUNNING;
}

void GoToSavedYaw::onHalted()
{
  ctx_->publishZero();
}

}  // namespace banyu_bt
