#pragma once

#include <chrono>
#include <string>

#include <behaviortree_cpp/action_node.h>

#include "banyu_bt/mission_context.hpp"

namespace banyu_bt
{

// Gerak kecepatan konstan (duration_s <= 0 berarti jalan sampai di-halt parent).
class Move : public BT::StatefulActionNode
{
public:
  Move(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);

  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double surge_ = 0.0;
  double sway_ = 0.0;
  double heave_ = 0.0;
  double yaw_ = 0.0;
  double duration_s_ = 0.0;
  bool keep_heave_on_exit_ = false;
  bool keep_surge_on_exit_ = false;
  bool hold_yaw_ = false;
  double hold_yaw_kp_ = 1.2;
  bool use_saved_yaw_ = false;
  double yaw_offset_deg_ = 0.0;
  double hold_yaw_deadband_deg_ = 1.5;
  double hold_yaw_min_cmd_ = 0.09;
  double hold_yaw_max_cmd_ = 0.25;
  double hold_yaw_target_ = 0.0;
  bool hold_yaw_active_ = false;
  bool hold_lateral_ = false;
  double lat_kp_ = 1.8;
  double lat_kd_ = 0.9;
  double lat_deadband_ = 0.02;
  double lat_min_cmd_ = 0.09;
  double lat_max_cmd_ = 0.25;
  bool align_pipe_ = false;
  double pipe_target_x_ = 0.0;
  double pipe_kp_sway_ = 0.6;
  double pipe_deadband_ = 0.02;
  double pipe_min_cmd_ = 0.09;
  double pipe_max_cmd_ = 0.22;
  bool hold_depth_ = false;
  std::string hold_depth_limit_;
  double hold_depth_kp_ = 1.2;
  double hold_depth_deadband_ = 0.015;
  double hold_depth_min_cmd_ = 0.09;
  double hold_depth_max_cmd_ = 0.22;
  bool hold_depth_no_up_ = false;
  double hold_depth_target_ = 0.0;
  bool hold_depth_active_ = false;
  double lat_x0_ = 0.0;
  double lat_y0_ = 0.0;
  double lat_yaw0_ = 0.0;
  bool hold_lat_active_ = false;
  double prev_lat_err_ = 0.0;
  bool has_prev_lat_ = false;
  std::chrono::steady_clock::time_point prev_lat_time_{};
  bool stop_on_stall_ = false;
  double stall_vel_thresh_ = 0.015;
  double stall_duration_s_ = 0.65;
  double stall_min_elapsed_s_ = 1.2;
  double stall_prev_x_ = 0.0;
  double stall_prev_y_ = 0.0;
  double v_fwd_est_ = 0.0;
  bool has_prev_stall_pose_ = false;
  bool in_stall_window_ = false;
  std::chrono::steady_clock::time_point stall_prev_time_{};
  std::chrono::steady_clock::time_point stall_start_{};
  std::chrono::steady_clock::time_point start_;
};

// Putar yaw relatif terhadap sudut saat onStart (+delta_deg = kiri/CCW).
class RotateYaw : public BT::StatefulActionNode
{
public:
  RotateYaw(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);

  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double delta_deg_ = 180.0;
  double tolerance_deg_ = 5.0;
  double kp_ = 1.5;
  double max_cmd_ = 0.35;
  double min_cmd_ = 0.0;
  double start_yaw_ = 0.0;
  double target_yaw_ = 0.0;
};

// Jaga QR di tengah dengan sway + yaw sambil opsional turun (gagal jika hilang > lost_frames).
class TrackQR : public BT::StatefulActionNode
{
public:
  TrackQR(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);

  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double kp_sway_ = 0.8;
  double kp_yaw_ = 0.4;
  double kp_surge_ = 0.0;
  double target_x_ = 0.0;
  double target_y_ = 0.0;
  double heave_ = 0.0;
  double max_cmd_ = 0.4;
  double min_cmd_ = 0.0;
  double deadband_ = 0.03;
  int lost_frames_ = 8;
  bool stop_at_bottom_ = false;
  bool hold_saved_yaw_ = false;
  double yaw_offset_deg_ = 180.0;
  double hold_yaw_kp_ = 0.9;
  double hold_yaw_deadband_deg_ = 1.5;
  double hold_yaw_min_cmd_ = 0.085;
  double hold_yaw_max_cmd_ = 0.15;
  double hold_yaw_target_ = 0.0;
  bool hold_yaw_active_ = false;
  double kd_sway_ = 0.0;
  double max_vel_sway_ = 0.0;
  double prev_pose_x_ = 0.0;
  double prev_pose_y_ = 0.0;
  double v_right_est_ = 0.0;
  bool has_prev_pose_ = false;
  std::chrono::steady_clock::time_point prev_pose_time_{};
  int local_lost_ticks_ = 0;
  bool search_on_lost_ = false;
  double search_cmd_ = 0.095;
  double search_dir_ = 1.0;
};

// Maju konstan sambil menjaga QR di tengah (berhenti oleh kondisi QRCloseEnough/QRGone).
class ForwardOnLine : public BT::StatefulActionNode
{
public:
  ForwardOnLine(
    const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);

  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double surge_ = 0.15;
  double kp_sway_ = 0.6;
  double kp_yaw_ = 0.3;
  double max_cmd_ = 0.4;
};

// Geser sway (+ opsional yaw) agar pusat pipa tepat di garis vertikal tengah frame.
class AlignPipe : public BT::StatefulActionNode
{
public:
  AlignPipe(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);

  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double kp_sway_ = 0.7;
  double kp_yaw_ = 0.0;
  double max_cmd_ = 0.30;
  double min_cmd_ = 0.09;
  double deadband_ = 0.03;
  int lost_frames_ = 25;
  double target_x_ = 0.0;
  bool hold_saved_yaw_ = false;
  double yaw_offset_deg_ = 180.0;
  double hold_yaw_kp_ = 1.4;
  double hold_yaw_deadband_deg_ = 1.5;
  double hold_yaw_min_cmd_ = 0.09;
  double hold_yaw_max_cmd_ = 0.25;
  double heave_ = 0.0;
  double hold_yaw_target_ = 0.0;
  bool hold_yaw_active_ = false;
  int local_lost_ticks_ = 0;
  double kd_sway_ = 0.0;
  double max_vel_sway_ = 0.0;
  double prev_pose_x_ = 0.0;
  double prev_pose_y_ = 0.0;
  double v_right_est_ = 0.0;
  bool has_prev_pose_ = false;
  std::chrono::steady_clock::time_point prev_pose_time_{};
  bool hold_depth_ = false;
  std::string hold_depth_limit_;
  double hold_depth_kp_ = 1.2;
  double hold_depth_deadband_ = 0.015;
  double hold_depth_min_cmd_ = 0.09;
  double hold_depth_max_cmd_ = 0.22;
  double hold_depth_target_ = 0.0;
  bool hold_depth_active_ = false;
};

// Simpan yaw IMU saat ini sebagai heading referensi lurus.
class SaveYaw : public BT::SyncActionNode
{
public:
  SaveYaw(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();
  BT::NodeStatus tick() override;

private:
  MissionContext::Ptr ctx_;
};

// Putar tertutup ke savedYaw + offset_deg hingga stabil dalam tolerance_deg.
class GoToSavedYaw : public BT::StatefulActionNode
{
public:
  GoToSavedYaw(
    const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);

  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double offset_deg_ = 180.0;
  double tolerance_deg_ = 2.0;
  double kp_ = 1.4;
  double max_cmd_ = 0.25;
  double min_cmd_ = 0.09;
  int settle_frames_ = 6;
  double target_yaw_ = 0.0;
  bool active_ = false;
  int settled_ticks_ = 0;
};

// Tahan perintah gerak nol selama hold_s detik lalu SUCCESS.
class Stop : public BT::StatefulActionNode
{
public:
  Stop(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);

  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double hold_s_ = 0.2;
  double heave_ = 0.0;
  std::chrono::steady_clock::time_point start_;
};

}  // namespace banyu_bt
