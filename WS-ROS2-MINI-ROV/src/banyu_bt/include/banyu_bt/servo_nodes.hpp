#pragma once

#include <chrono>
#include <string>

#include <behaviortree_cpp/action_node.h>

#include "banyu_bt/mission_context.hpp"

namespace banyu_bt
{

// Gerakkan sudut servo suction (radian) lalu tunggu wait_s.
class ServoSet : public BT::StatefulActionNode
{
public:
  ServoSet(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double wait_s_ = 1.5;
  double surge_ = 0.0;
  double heave_ = 0.0;
  bool align_pipe_ = false;
  double pipe_target_x_ = 0.0;
  double pipe_kp_sway_ = 0.6;
  double pipe_deadband_ = 0.02;
  double pipe_min_cmd_ = 0.09;
  double pipe_max_cmd_ = 0.22;
  bool hold_yaw_ = false;
  bool use_saved_yaw_ = false;
  double yaw_offset_deg_ = 180.0;
  double hold_yaw_kp_ = 1.4;
  double hold_yaw_deadband_deg_ = 1.5;
  double hold_yaw_min_cmd_ = 0.09;
  double hold_yaw_max_cmd_ = 0.25;
  double hold_yaw_target_ = 0.0;
  bool hold_yaw_active_ = false;
  bool hold_depth_ = false;
  std::string hold_depth_limit_;
  double hold_depth_kp_ = 1.2;
  double hold_depth_deadband_ = 0.015;
  double hold_depth_min_cmd_ = 0.09;
  double hold_depth_max_cmd_ = 0.22;
  bool hold_depth_no_up_ = false;
  double hold_depth_target_ = 0.0;
  bool hold_depth_active_ = false;
  std::chrono::steady_clock::time_point start_;
};

// Gerakkan sudut tilt gripper (radian) lalu tunggu wait_s.
class GripperTiltSet : public BT::StatefulActionNode
{
public:
  GripperTiltSet(
    const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double wait_s_ = 0.5;
  std::chrono::steady_clock::time_point start_;
};

// Kirim perintah attach gripper lalu tunggu wait_s & konfirmasi grip.
class SuctionAttach : public BT::StatefulActionNode
{
public:
  SuctionAttach(
    const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double wait_s_ = 1.0;
  double surge_ = 0.0;
  double heave_ = 0.0;
  bool align_pipe_ = false;
  double pipe_target_x_ = 0.0;
  double pipe_kp_sway_ = 0.6;
  double pipe_deadband_ = 0.02;
  double pipe_min_cmd_ = 0.09;
  double pipe_max_cmd_ = 0.22;
  bool hold_yaw_ = false;
  bool use_saved_yaw_ = false;
  double yaw_offset_deg_ = 180.0;
  double hold_yaw_kp_ = 1.4;
  double hold_yaw_deadband_deg_ = 1.5;
  double hold_yaw_min_cmd_ = 0.09;
  double hold_yaw_max_cmd_ = 0.25;
  double hold_yaw_target_ = 0.0;
  bool hold_yaw_active_ = false;
  bool hold_depth_ = false;
  std::string hold_depth_limit_;
  double hold_depth_kp_ = 1.2;
  double hold_depth_deadband_ = 0.015;
  double hold_depth_min_cmd_ = 0.09;
  double hold_depth_max_cmd_ = 0.22;
  bool hold_depth_no_up_ = false;
  double hold_depth_target_ = 0.0;
  bool hold_depth_active_ = false;
  bool require_confirm_ = false;
  bool confirmed_logged_ = false;
  std::chrono::steady_clock::time_point start_;
  std::chrono::steady_clock::time_point last_attach_send_;
};

// Lepas payload dari gripper (kirim detach dan opsional buka servo capit).
class SuctionDetach : public BT::StatefulActionNode
{
public:
  SuctionDetach(
    const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double wait_s_ = 1.2;
  bool open_servo_ = true;
  double servo_angle_ = 0.50;
  std::chrono::steady_clock::time_point start_;
  std::chrono::steady_clock::time_point last_detach_send_;
};

// Ubah mode terbang ArduSub lewat /mavros/set_mode (MANUAL, ALT_HOLD, dll.).
class SetFlightMode : public BT::StatefulActionNode
{
public:
  SetFlightMode(
    const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  std::string mode_ = "ALT_HOLD";
  double timeout_s_ = 3.0;
  bool sent_ = false;
  std::chrono::steady_clock::time_point start_;
  rclcpp::Client<mavros_msgs::srv::SetMode>::SharedFuture future_;
};

// Cabang pengaman terakhir: nolkan gerak, amankan servo, kembalikan ke MANUAL, lalu FAILURE.
class SafeStop : public BT::StatefulActionNode
{
public:
  SafeStop(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
};

}  // namespace banyu_bt
