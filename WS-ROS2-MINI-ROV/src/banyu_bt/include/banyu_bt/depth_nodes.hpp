#pragma once

#include <string>

#include <behaviortree_cpp/action_node.h>
#include <behaviortree_cpp/condition_node.h>

#include "banyu_bt/mission_context.hpp"

namespace banyu_bt
{

// Cek batas depth rel_alt terhadap depth_bottom atau depth_top.
class AtDepthLimit : public BT::ConditionNode
{
public:
  AtDepthLimit(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();
  BT::NodeStatus tick() override;

private:
  MissionContext::Ptr ctx_;
};

// Naik/turun tertutup sejauh delta_m dari depth awal (+ = naik ke permukaan).
class AscendBy : public BT::StatefulActionNode
{
public:
  AscendBy(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double delta_m_ = 0.1;
  double kp_ = 0.8;
  double tolerance_m_ = 0.03;
  double max_cmd_ = 0.35;
  double min_cmd_ = 0.15;
  double target_depth_ = 0.0;
};

// Simpan depth rel_alt saat ini untuk dipakai GoToSavedDepth nanti.
class SaveDepth : public BT::SyncActionNode
{
public:
  SaveDepth(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();
  BT::NodeStatus tick() override;

private:
  MissionContext::Ptr ctx_;
};

// Naik/turun tertutup menuju kedalaman yang sebelumnya disimpan SaveDepth.
class GoToSavedDepth : public BT::StatefulActionNode
{
public:
  GoToSavedDepth(
    const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();

  BT::NodeStatus onStart() override;
  BT::NodeStatus onRunning() override;
  void onHalted() override;

private:
  MissionContext::Ptr ctx_;
  double kp_ = 0.8;
  double tolerance_m_ = 0.04;
  double max_cmd_ = 0.35;
  double min_cmd_ = 0.15;
  double target_depth_ = 0.0;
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
};

}  // namespace banyu_bt
