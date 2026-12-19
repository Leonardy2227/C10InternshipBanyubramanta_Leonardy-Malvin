#pragma once

#include <chrono>
#include <string>

#include <behaviortree_cpp/condition_node.h>

#include "banyu_bt/mission_context.hpp"

namespace banyu_bt
{

// True jika QR terlihat min_frames berturut-turut (dengan hold_frames debounce).
class QRVisible : public BT::ConditionNode
{
public:
  QRVisible(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();
  BT::NodeStatus tick() override;

private:
  MissionContext::Ptr ctx_;
  int hold_left_ = 0;
};

// True setelah QR hilang selama frames berturut-turut.
class QRGone : public BT::ConditionNode
{
public:
  QRGone(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();
  BT::NodeStatus tick() override;

private:
  MissionContext::Ptr ctx_;
};

// True jika box QR cukup besar (>= close_ratio) atau menyentuh tepi gambar.
class QRCloseEnough : public BT::ConditionNode
{
public:
  QRCloseEnough(
    const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();
  BT::NodeStatus tick() override;

private:
  MissionContext::Ptr ctx_;
};

// True jika |error_x| <= align_ratio selama min_frames frame berturut-turut.
class QRAligned : public BT::ConditionNode
{
public:
  QRAligned(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();
  BT::NodeStatus tick() override;

private:
  MissionContext::Ptr ctx_;
  int hold_left_ = 0;
  int consec_aligned_ = 0;
  std::chrono::steady_clock::time_point last_det_update_{};
  bool logged_ = false;
  double prev_pose_x_ = 0.0;
  double prev_pose_y_ = 0.0;
  double v_right_est_ = 0.0;
  bool has_prev_pose_ = false;
  std::chrono::steady_clock::time_point prev_pose_time_{};
  bool in_align_window_ = false;
  std::chrono::steady_clock::time_point align_start_{};
  int lost_grace_ticks_ = 0;
  bool has_last_tick_ = false;
  std::chrono::steady_clock::time_point last_tick_time_{};
};

// True setelah isi QR masuk di /qr/result.
class QRDecoded : public BT::ConditionNode
{
public:
  QRDecoded(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();
  BT::NodeStatus tick() override;

private:
  MissionContext::Ptr ctx_;
  bool logged_ = false;
};

// True jika huruf target terdeteksi min_frames berturut-turut di /letter/detection.
class LetterVisible : public BT::ConditionNode
{
public:
  LetterVisible(
    const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();
  BT::NodeStatus tick() override;

private:
  MissionContext::Ptr ctx_;
  int hold_left_ = 0;
  bool logged_ = false;
};

// True jika pipa terdeteksi min_frames berturut-turut di /pipe/detection.
class PipeVisible : public BT::ConditionNode
{
public:
  PipeVisible(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();
  BT::NodeStatus tick() override;

private:
  MissionContext::Ptr ctx_;
  int hold_left_ = 0;
  bool logged_ = false;
};

// True jika pipa hilang selama frames berturut-turut.
class PipeGone : public BT::ConditionNode
{
public:
  PipeGone(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();
  BT::NodeStatus tick() override;

private:
  MissionContext::Ptr ctx_;
};

// True jika |errX| pipa <= align_ratio selama min_frames frame berturut-turut.
class PipeAligned : public BT::ConditionNode
{
public:
  PipeAligned(const std::string & name, const BT::NodeConfig & config, MissionContext::Ptr ctx);
  static BT::PortsList providedPorts();
  BT::NodeStatus tick() override;

private:
  MissionContext::Ptr ctx_;
  int hold_left_ = 0;
  int consec_aligned_ = 0;
  std::chrono::steady_clock::time_point last_det_update_{};
  bool logged_ = false;
  double prev_pose_x_ = 0.0;
  double prev_pose_y_ = 0.0;
  double v_right_est_ = 0.0;
  bool has_prev_pose_ = false;
  std::chrono::steady_clock::time_point prev_pose_time_{};
  bool in_align_window_ = false;
  std::chrono::steady_clock::time_point align_start_{};
  int lost_grace_ticks_ = 0;
  bool has_last_tick_ = false;
  std::chrono::steady_clock::time_point last_tick_time_{};
};

}  // namespace banyu_bt
