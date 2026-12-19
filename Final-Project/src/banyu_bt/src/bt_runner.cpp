#include <algorithm>
#include <chrono>
#include <cctype>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <type_traits>
#include <vector>

#include <ament_index_cpp/get_package_share_directory.hpp>
#include <behaviortree_cpp/bt_factory.h>
#include <behaviortree_cpp/decorators/subtree_node.h>
#include <behaviortree_cpp/loggers/abstract_logger.h>
#include <behaviortree_cpp/loggers/groot2_publisher.h>
#include <rclcpp/rclcpp.hpp>

#include <std_msgs/msg/string.hpp>
#include <mavros_msgs/msg/state.hpp>

#include "banyu_bt/depth_nodes.hpp"
#include "banyu_bt/mission_context.hpp"
#include "banyu_bt/motion_nodes.hpp"
#include "banyu_bt/servo_nodes.hpp"
#include "banyu_bt/vision_nodes.hpp"

namespace banyu_bt
{

namespace
{

// ---------------------------------------------------------------------------
// 1. Helper parameter & blackboard
// ---------------------------------------------------------------------------
std::string toUpper(std::string s)
{
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::toupper(c));
  });
  return s;
}

double getOrDeclareDouble(rclcpp::Node & node, const std::string & name, double def)
{
  if (!node.has_parameter(name)) {
    rcl_interfaces::msg::ParameterDescriptor desc;
    desc.dynamic_typing = true;
    node.declare_parameter(name, rclcpp::ParameterValue(def), desc);
  }
  const auto pv = node.get_parameter(name).get_parameter_value();
  if (pv.get_type() == rclcpp::PARAMETER_INTEGER) {
    return static_cast<double>(pv.get<int64_t>());
  }
  return pv.get<double>();
}

template<typename T>
T getParam(rclcpp::Node & node, const std::string & name, const T & def)
{
  if constexpr (std::is_same_v<T, double>) {
    return getOrDeclareDouble(node, name, def);
  } else {
    return node.declare_parameter<T>(name, def);
  }
}

template<typename T>
void putBlackboard(
  const BT::Blackboard::Ptr & bb, rclcpp::Node & node, const std::string & key,
  const T & def)
{
  if constexpr (std::is_same_v<T, double>) {
    bb->set(key, getOrDeclareDouble(node, key, def));
  } else {
    if (!node.has_parameter(key)) {
      node.declare_parameter<T>(key, def);
    }
    bb->set(key, node.get_parameter(key).get_value<T>());
  }
}

// ---------------------------------------------------------------------------
// 2. Load parameter runtime node ROS
// ---------------------------------------------------------------------------
MissionParams loadRuntimeParams(rclcpp::Node & node)
{
  MissionParams p;
  p.cmd_vel_topic = getParam<std::string>(node, "cmd_vel_topic", p.cmd_vel_topic);
  p.qr_detection_topic =
    getParam<std::string>(node, "qr_detection_topic", p.qr_detection_topic);
  p.qr_result_topic = getParam<std::string>(node, "qr_result_topic", p.qr_result_topic);
  p.letter_detection_topic =
    getParam<std::string>(node, "letter_detection_topic", p.letter_detection_topic);
  p.pipe_detection_topic =
    getParam<std::string>(node, "pipe_detection_topic", p.pipe_detection_topic);
  p.servo_topic = getParam<std::string>(node, "servo_topic", p.servo_topic);
  p.gripper_tilt_topic =
    getParam<std::string>(node, "gripper_tilt_topic", p.gripper_tilt_topic);
  p.suction_attach_topic =
    getParam<std::string>(node, "suction_attach_topic", p.suction_attach_topic);
  p.suction_detach_topic =
    getParam<std::string>(node, "suction_detach_topic", p.suction_detach_topic);
  p.gripper_attached_topic =
    getParam<std::string>(node, "gripper_attached_topic", p.gripper_attached_topic);
  p.set_mode_service = getParam<std::string>(node, "set_mode_service", p.set_mode_service);
  p.imu_topic = getParam<std::string>(node, "imu_topic", p.imu_topic);
  p.depth_topic = getParam<std::string>(node, "depth_topic", p.depth_topic);
  p.vehicle_pose_topic =
    getParam<std::string>(node, "vehicle_pose_topic", p.vehicle_pose_topic);
  p.mode_topic = getParam<std::string>(node, "mode_topic", p.mode_topic);
  p.status_topic = getParam<std::string>(node, "status_topic", p.status_topic);
  p.tree_file = getParam<std::string>(node, "tree_file", p.tree_file);
  p.tree_id = getParam<std::string>(node, "tree_id", p.tree_id);
  p.servo_backend = getParam<std::string>(node, "servo_backend", p.servo_backend);
  p.mode_auto_values =
    getParam<std::vector<std::string>>(node, "mode_auto_values", p.mode_auto_values);
  p.tick_hz = getParam<double>(node, "tick_hz", p.tick_hz);
  p.groot2_port = getParam<int>(node, "groot2_port", p.groot2_port);
  p.auto_start_delay_s =
    getParam<double>(node, "auto_start_delay_s", p.auto_start_delay_s);
  p.max_cmd = getParam<double>(node, "max_cmd", p.max_cmd);
  p.servo_safe = getParam<double>(node, "servo_safe", p.servo_safe);
  p.qr_surge_sign = getParam<double>(node, "qr_surge_sign", p.qr_surge_sign);
  p.qr_sway_sign = getParam<double>(node, "qr_sway_sign", p.qr_sway_sign);
  p.qr_yaw_sign = getParam<double>(node, "qr_yaw_sign", p.qr_yaw_sign);
  p.pipe_sway_sign = getParam<double>(node, "pipe_sway_sign", p.pipe_sway_sign);
  p.pipe_yaw_sign = getParam<double>(node, "pipe_yaw_sign", p.pipe_yaw_sign);
  p.depth_dock = getParam<double>(node, "depth_dock", p.depth_dock);
  p.depth_bottom = getParam<double>(node, "depth_bottom", p.depth_bottom);
  p.depth_top = getParam<double>(node, "depth_top", p.depth_top);
  p.depth_release = getParam<double>(node, "depth_release", p.depth_release);
  return p;
}

// ---------------------------------------------------------------------------
// 3. Isi blackboard untuk semua port "{key}" di misi_auto.xml
// ---------------------------------------------------------------------------
void loadBlackboard(const BT::Blackboard::Ptr & bb, rclcpp::Node & node)
{
  // Timeout tiap tahap (ms)
  putBlackboard<int>(bb, node, "timeout_persiapan_ms", 60000);
  putBlackboard<int>(bb, node, "timeout_caridecodeqr_ms", 120000);
  putBlackboard<int>(bb, node, "timeout_dockingpipa_ms", 120000);
  putBlackboard<int>(bb, node, "timeout_grip_ms", 120000);
  putBlackboard<int>(bb, node, "timeout_naik_ms", 90000);
  putBlackboard<int>(bb, node, "timeout_release_ms", 180000);
  putBlackboard<int>(bb, node, "timeout_cariqr_ms", 90000);
  putBlackboard<int>(bb, node, "timeout_turunscan_ms", 90000);
  putBlackboard<int>(bb, node, "timeout_docking_ms", 90000);
  putBlackboard<int>(bb, node, "timeout_pasang_ms", 90000);
  putBlackboard<int>(bb, node, "timeout_naikcaria_ms", 90000);

  // Gripper capit 2 jari (+0.50=buka, -0.28=tutup) & tilt (0.0=lurus depan)
  putBlackboard<double>(bb, node, "servo_down", 0.50);
  putBlackboard<double>(bb, node, "servo_attach", -0.28);
  putBlackboard<double>(bb, node, "servo_wait_s", 1.0);
  putBlackboard<double>(bb, node, "gripper_tilt_straight", 0.0);
  putBlackboard<double>(bb, node, "tilt_wait_s", 0.5);
  putBlackboard<double>(bb, node, "attach_wait_s", 1.0);
  putBlackboard<bool>(bb, node, "grip_require_confirm", false);

  // 1. Persiapan & 2. CariDecodeQR
  putBlackboard<double>(bb, node, "start_hold_s", 0.8);
  putBlackboard<double>(bb, node, "stage_pause_s", 1.5);
  putBlackboard<double>(bb, node, "rotate_first_deg", -90.0);
  putBlackboard<double>(bb, node, "rotate_second_deg", -90.0);
  putBlackboard<double>(bb, node, "rotate_180_deg", 180.0);
  putBlackboard<double>(bb, node, "rotate_tolerance_deg", 5.0);
  putBlackboard<double>(bb, node, "rotate_kp", 2.0);
  putBlackboard<double>(bb, node, "rotate_max_cmd", 0.65);
  putBlackboard<double>(bb, node, "rotate_min_cmd", 0.12);
  putBlackboard<double>(bb, node, "initial_descend_speed", -0.18);
  putBlackboard<double>(bb, node, "initial_descend_s", 3.0);
  putBlackboard<double>(bb, node, "cari_qr_back_speed", -0.14);
  putBlackboard<double>(bb, node, "cari_qr_move_duration_s", 0.0);
  putBlackboard<int>(bb, node, "qr_visible_min_frames", 3);
  putBlackboard<int>(bb, node, "qr_visible_hold_frames", 2);
  putBlackboard<int>(bb, node, "qr_decode_max_retries", 4);
  putBlackboard<double>(bb, node, "qr_decode_wait_s", 1.5);
  putBlackboard<double>(bb, node, "qr_retry_fwd_speed", 0.14);
  putBlackboard<double>(bb, node, "qr_retry_fwd_s", 0.8);
  putBlackboard<double>(bb, node, "qr_retry_down_speed", -0.18);
  putBlackboard<double>(bb, node, "qr_retry_down_s", 0.8);

  // 3. PutarDanDockingPipa
  putBlackboard<double>(bb, node, "pipe_ascend_speed", 0.18);
  putBlackboard<double>(bb, node, "pipe_search_left_speed", -0.16);
  putBlackboard<int>(bb, node, "pipe_visible_min_frames", 3);
  putBlackboard<int>(bb, node, "pipe_visible_hold_frames", 2);
  putBlackboard<double>(bb, node, "pipe_align_ratio", 0.08);
  putBlackboard<double>(bb, node, "pipe_target_x", 0.0);
  putBlackboard<int>(bb, node, "pipe_align_min_frames", 4);
  putBlackboard<int>(bb, node, "pipe_align_hold_frames", 2);
  putBlackboard<double>(bb, node, "pipe_kp_sway", 0.7);
  putBlackboard<double>(bb, node, "pipe_kp_yaw", 0.0);
  putBlackboard<double>(bb, node, "pipe_max_cmd", 0.30);
  putBlackboard<double>(bb, node, "pipe_min_cmd", 0.09);
  putBlackboard<double>(bb, node, "pipe_deadband", 0.03);
  putBlackboard<int>(bb, node, "pipe_lost_frames", 25);
  putBlackboard<double>(bb, node, "dock_yaw_offset_deg", 180.0);
  putBlackboard<double>(bb, node, "align_yaw_tolerance_deg", 2.0);
  putBlackboard<double>(bb, node, "align_yaw_kp", 1.4);
  putBlackboard<double>(bb, node, "align_yaw_max_cmd", 0.25);
  putBlackboard<double>(bb, node, "align_yaw_min_cmd", 0.09);
  putBlackboard<int>(bb, node, "align_yaw_settle_frames", 6);
  putBlackboard<double>(bb, node, "pipe_align_yaw_tol_deg", 2.5);
  putBlackboard<double>(bb, node, "pipe_hold_yaw_kp", 1.4);
  putBlackboard<double>(bb, node, "pipe_hold_yaw_deadband_deg", 1.5);
  putBlackboard<double>(bb, node, "pipe_hold_yaw_min_cmd", 0.09);
  putBlackboard<double>(bb, node, "pipe_hold_yaw_max_cmd", 0.25);

  // 4. PendekatanDanGrip
  putBlackboard<double>(bb, node, "saved_depth_kp", 0.8);
  putBlackboard<double>(bb, node, "saved_depth_tolerance", 0.04);
  putBlackboard<double>(bb, node, "saved_depth_max_cmd", 0.35);
  putBlackboard<double>(bb, node, "saved_depth_min_cmd", 0.15);
  putBlackboard<double>(bb, node, "approach_back_speed", -0.16);
  putBlackboard<double>(bb, node, "approach_back_s", 2.0);
  putBlackboard<double>(bb, node, "approach_fwd_speed", 0.16);
  putBlackboard<double>(bb, node, "approach_fwd_s", 3.5);
  putBlackboard<double>(bb, node, "floor_hold_heave", -0.12);

  // TurunScan & Docking
  putBlackboard<double>(bb, node, "scan_down_speed", -0.15);
  putBlackboard<double>(bb, node, "scan_down_duration_s", 0.0);
  putBlackboard<double>(bb, node, "approach_surge", 0.18);
  putBlackboard<double>(bb, node, "forward_kp_sway", 0.6);
  putBlackboard<double>(bb, node, "forward_kp_yaw", 0.3);
  putBlackboard<double>(bb, node, "forward_max_cmd", 0.4);
  putBlackboard<int>(bb, node, "track_lost_frames", 30);
  putBlackboard<int>(bb, node, "qr_close_margin_px", 40);
  putBlackboard<double>(bb, node, "qr_close_ratio", 0.35);
  putBlackboard<int>(bb, node, "qr_close_min_frames", 3);

  putBlackboard<double>(bb, node, "qr_align_ratio", 0.12);
  putBlackboard<double>(bb, node, "qr_align_ratio_y", 0.12);
  putBlackboard<int>(bb, node, "qr_align_min_frames", 3);
  putBlackboard<int>(bb, node, "qr_align_hold_frames", 2);
  putBlackboard<double>(bb, node, "qr_dock_target_x", 0.0);
  putBlackboard<double>(bb, node, "qr_dock_target_y", 0.18);
  putBlackboard<double>(bb, node, "qr_fine_align_ratio", 0.08);
  putBlackboard<double>(bb, node, "qr_fine_align_ratio_y", 0.08);
  putBlackboard<int>(bb, node, "qr_fine_align_min_frames", 5);
  putBlackboard<double>(bb, node, "track_kp_sway", 0.8);
  putBlackboard<double>(bb, node, "track_kp_yaw", 0.4);
  putBlackboard<double>(bb, node, "track_kp_surge", 0.8);
  putBlackboard<double>(bb, node, "track_heave", 0.0);
  putBlackboard<double>(bb, node, "track_max_cmd", 0.4);
  putBlackboard<double>(bb, node, "track_min_cmd", 0.09);
  putBlackboard<double>(bb, node, "track_deadband", 0.04);
  putBlackboard<double>(bb, node, "dock_surge", 0.12);
  putBlackboard<double>(bb, node, "dock_kp_surge", 0.8);
  putBlackboard<double>(bb, node, "dock_kp_sway", 0.8);
  putBlackboard<double>(bb, node, "dock_kp_yaw", 0.15);
  putBlackboard<double>(bb, node, "dock_descend_speed", -0.22);
  putBlackboard<double>(bb, node, "dock_max_cmd", 0.30);
  putBlackboard<double>(bb, node, "dock_min_cmd", 0.09);
  putBlackboard<double>(bb, node, "dock_deadband", 0.04);
  putBlackboard<double>(bb, node, "dock_depth_tolerance", 0.03);
  putBlackboard<int>(bb, node, "qr_gone_frames", 12);

  // Pasang & NaikCariA
  putBlackboard<double>(bb, node, "bottom_descend_speed", -0.15);
  putBlackboard<double>(bb, node, "bottom_tolerance", 0.03);
  putBlackboard<double>(bb, node, "ascend_small_m", 0.10);
  putBlackboard<double>(bb, node, "ascend_kp", 0.8);
  putBlackboard<double>(bb, node, "ascend_tolerance", 0.03);
  putBlackboard<double>(bb, node, "ascend_max_cmd", 0.35);
  putBlackboard<double>(bb, node, "ascend_min_cmd", 0.18);
  putBlackboard<double>(bb, node, "top_ascend_speed", 0.20);

  putBlackboard<int>(bb, node, "letter_min_frames", 3);
  putBlackboard<int>(bb, node, "letter_hold_frames", 2);
  putBlackboard<double>(bb, node, "letter_turn_rate", 0.25);
  putBlackboard<std::string>(bb, node, "letter_target", "A");

  // 6. LepasPayloadDiPipa
  putBlackboard<double>(bb, node, "release_turn_left_speed", -0.18);
  putBlackboard<double>(bb, node, "release_approach_speed", 0.10);
  putBlackboard<double>(bb, node, "release_final_fwd_speed", 0.11);
  putBlackboard<double>(bb, node, "release_back_speed", -0.095);
  putBlackboard<double>(bb, node, "release_back_s", 2.0);
  putBlackboard<double>(bb, node, "release_align_duration_s", 2.5);
  putBlackboard<double>(bb, node, "release_exit_back_s", 2.0);
}

// ---------------------------------------------------------------------------
// 4. Logger perpindahan sub-tree misi
// ---------------------------------------------------------------------------
class StageLogger : public BT::StatusChangeLogger
{
public:
  using Callback = std::function<void(const std::string &)>;

  StageLogger(BT::Tree & tree, Callback cb)
  : BT::StatusChangeLogger(tree.rootNode()), cb_(std::move(cb))
  {
  }

  void callback(
    BT::Duration, const BT::TreeNode & node, BT::NodeStatus prev,
    BT::NodeStatus status) override
  {
    if (status != BT::NodeStatus::RUNNING || prev == BT::NodeStatus::RUNNING) {
      return;
    }
    static const std::set<std::string> stages = {
      "Persiapan", "CariDecodeQR", "PutarDanDockingPipa", "PendekatanDanGrip", "NaikKeAtas",
      "LepasPayloadDiPipa",
      "CariQR", "TurunScan", "Docking", "Pasang", "NaikCariA"};
    std::string name = node.name();
    if (node.type() == BT::NodeType::SUBTREE) {
      const auto * sub = dynamic_cast<const BT::SubTreeNode *>(&node);
      if (sub != nullptr) {
        name = sub->subtreeID();
      }
    }
    if (stages.count(name) > 0) {
      cb_(name);
    }
  }

  void flush() override {}

private:
  Callback cb_;
};

}  // namespace

// ---------------------------------------------------------------------------
// 5. Runner utama BehaviorTree
// ---------------------------------------------------------------------------
class BtRunner
{
public:
  BtRunner(
    rclcpp::Node::SharedPtr node, MissionParams params, MissionContext::Ptr ctx)
  : node_(std::move(node)), params_(std::move(params)), ctx_(std::move(ctx))
  {
  }

  void setup()
  {
    require_armed_ = node_->declare_parameter<bool>("require_armed", true);
    const std::string state_topic =
      node_->declare_parameter<std::string>("mavros_state_topic", "/mavros/state");

    // QoS transient_local agar state armed terbaru langsung diterima.
    rclcpp::QoS state_qos(10);
    state_qos.reliable().transient_local();
    state_sub_ = node_->create_subscription<mavros_msgs::msg::State>(
      state_topic, state_qos,
      [this](const mavros_msgs::msg::State::SharedPtr msg) {
        armed_ = msg->armed;
        if (msg->connected) {
          connected_ = true;
        }
      });

    registerNodes();

    std::string xml = params_.tree_file;
    if (xml.empty()) {
      xml = ament_index_cpp::get_package_share_directory("banyu_bt") +
        "/trees/misi_auto.xml";
    }
    RCLCPP_INFO(
      node_->get_logger(), "Loading BehaviorTree: %s (tree_id=%s)",
      xml.c_str(), params_.tree_id.c_str());
    factory_.registerBehaviorTreeFromFile(xml);

    rclcpp::QoS latched(10);
    latched.transient_local();
    status_pub_ = node_->create_publisher<std_msgs::msg::String>(
      params_.status_topic, latched);

    rclcpp::QoS mode_qos(1);
    mode_qos.transient_local();
    mode_sub_ = node_->create_subscription<std_msgs::msg::String>(
      params_.mode_topic, mode_qos,
      [this](const std_msgs::msg::String::SharedPtr msg) { onMode(msg->data); });

    buildTree();

    // Timer tick BT (default 20 Hz).
    const double hz = std::max(1.0, params_.tick_hz);
    timer_ = node_->create_wall_timer(
      std::chrono::duration<double>(1.0 / hz), [this]() { tick(); });

    publishStatus("IDLE");
    RCLCPP_INFO(
      node_->get_logger(),
      "bt_runner siap: tick %.1f Hz, tunggu %s == %s. Qos latched.",
      hz, params_.mode_topic.c_str(),
      params_.mode_auto_values.empty() ? "(kosong)" : params_.mode_auto_values.front().c_str());
  }

  void tick()
  {
    if (!auto_mode_ || done_) {
      return;
    }

    // Tunggu jeda awal & status armed sebelum tick pertama.
    if (waiting_) {
      const double elapsed = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - auto_since_).count();
      if (elapsed < params_.auto_start_delay_s) {
        return;
      }
      if (require_armed_ && !armed_) {
        if (!warned_arm_) {
          warned_arm_ = true;
          RCLCPP_WARN(
            node_->get_logger(),
            ">>> AUTO diterima tapi ROV belum armed; tick ditahan sampai armed=true.");
        }
        return;
      }
      waiting_ = false;
      RCLCPP_INFO(node_->get_logger(), ">>> BT START (tree_id=%s)", params_.tree_id.c_str());
      publishRunning();
    }

    const BT::NodeStatus status = tree_->tickOnce();
    if (status == BT::NodeStatus::RUNNING) {
      publishRunning();
      return;
    }

    done_ = true;
    tree_->haltTree();
    ctx_->publishZero();
    if (status == BT::NodeStatus::SUCCESS) {
      RCLCPP_INFO(node_->get_logger(), ">>> MISI SELESAI (SUCCESS)");
      publishStatus("SUCCESS");
    } else {
      RCLCPP_ERROR(
        node_->get_logger(),
        ">>> MISI GAGAL (SafeStop) pada tahap terakhir '%s'.",
        current_stage_.empty() ? "(belum ada tahap)" : current_stage_.c_str());
      publishStatus("FAILURE");
    }
  }

private:
  // Daftarkan semua custom node ke factory BehaviorTree.CPP.
  void registerNodes()
  {
    factory_.registerNodeType<Move>("Move", ctx_);
    factory_.registerNodeType<RotateYaw>("RotateYaw", ctx_);
    factory_.registerNodeType<TrackQR>("TrackQR", ctx_);
    factory_.registerNodeType<ForwardOnLine>("ForwardOnLine", ctx_);
    factory_.registerNodeType<AlignPipe>("AlignPipe", ctx_);
    factory_.registerNodeType<Stop>("Stop", ctx_);
    factory_.registerNodeType<SaveYaw>("SaveYaw", ctx_);
    factory_.registerNodeType<GoToSavedYaw>("GoToSavedYaw", ctx_);

    factory_.registerNodeType<ServoSet>("ServoSet", ctx_);
    factory_.registerNodeType<GripperTiltSet>("GripperTiltSet", ctx_);
    factory_.registerNodeType<SuctionAttach>("SuctionAttach", ctx_);
    factory_.registerNodeType<SuctionDetach>("SuctionDetach", ctx_);
    factory_.registerNodeType<SetFlightMode>("SetFlightMode", ctx_);
    factory_.registerNodeType<SafeStop>("SafeStop", ctx_);

    factory_.registerNodeType<QRVisible>("QRVisible", ctx_);
    factory_.registerNodeType<QRDecoded>("QRDecoded", ctx_);
    factory_.registerNodeType<QRCloseEnough>("QRCloseEnough", ctx_);
    factory_.registerNodeType<QRAligned>("QRAligned", ctx_);
    factory_.registerNodeType<QRGone>("QRGone", ctx_);
    factory_.registerNodeType<LetterVisible>("LetterVisible", ctx_);
    factory_.registerNodeType<PipeVisible>("PipeVisible", ctx_);
    factory_.registerNodeType<PipeGone>("PipeGone", ctx_);
    factory_.registerNodeType<PipeAligned>("PipeAligned", ctx_);

    factory_.registerNodeType<AtDepthLimit>("AtDepthLimit", ctx_);
    factory_.registerNodeType<AscendBy>("AscendBy", ctx_);
    factory_.registerNodeType<SaveDepth>("SaveDepth", ctx_);
    factory_.registerNodeType<GoToSavedDepth>("GoToSavedDepth", ctx_);
  }

  // Callback topik /mode: AUTO memulai misi baru, MANUAL menghentikan BT.
  void onMode(const std::string & raw)
  {
    const std::string mode = toUpper(raw);
    const bool is_auto = std::find(
      params_.mode_auto_values.begin(), params_.mode_auto_values.end(), mode) !=
      params_.mode_auto_values.end();

    if (is_auto) {
      if (auto_mode_) {
        return;
      }
      auto_mode_ = true;
      done_ = false;
      waiting_ = true;
      warned_arm_ = false;
      auto_since_ = std::chrono::steady_clock::now();
      buildTree();
      ctx_->reset();
      ctx_->publishZero();
      RCLCPP_INFO(
        node_->get_logger(),
        ">>> MODE AUTO diterima: tree di-reset, tunggu %.1f s sebelum tick.",
        params_.auto_start_delay_s);
      publishStatus("WAITING");
      return;
    }

    if (mode == "MANUAL" && auto_mode_) {
      auto_mode_ = false;
      waiting_ = false;
      done_ = false;
      tree_->haltTree();
      ctx_->publishZero();
      ctx_->setServo(params_.servo_safe);
      RCLCPP_INFO(
        node_->get_logger(), ">>> MODE MANUAL: BT halted, gerak nol, servo aman.");
      publishStatus("IDLE");
    }
  }

  void loadAllBlackboards(BT::Tree & tree)
  {
    loadBlackboard(tree.rootBlackboard(), *node_);
    for (auto & subtree : tree.subtrees) {
      if (subtree && subtree->blackboard) {
        loadBlackboard(subtree->blackboard, *node_);
      }
    }
  }

  void buildTree()
  {
    groot_.reset();
    stage_logger_.reset();
    current_stage_.clear();

    tree_ = std::make_unique<BT::Tree>(factory_.createTree(params_.tree_id));
    loadAllBlackboards(*tree_);

    try {
      groot_ = std::make_unique<BT::Groot2Publisher>(*tree_, params_.groot2_port);
      RCLCPP_INFO(
        node_->get_logger(), "Groot2Publisher aktif di port %d.", params_.groot2_port);
    } catch (const std::exception & e) {
      RCLCPP_WARN(node_->get_logger(), "Groot2Publisher gagal start: %s", e.what());
    }

    stage_logger_ = std::make_unique<StageLogger>(*tree_, [this](const std::string & s) {
      current_stage_ = s;
      RCLCPP_INFO(node_->get_logger(), ">>> TAHAP: %s", s.c_str());
      publishRunning();
    });
  }

  void publishRunning()
  {
    publishStatus(current_stage_.empty() ? "RUNNING" : "RUNNING:" + current_stage_);
  }

  void publishStatus(const std::string & s)
  {
    if (s == last_status_ || !status_pub_) {
      return;
    }
    last_status_ = s;
    status_pub_->publish(std_msgs::msg::String().set__data(s));
  }

  rclcpp::Node::SharedPtr node_;
  MissionParams params_;
  MissionContext::Ptr ctx_;

  BT::BehaviorTreeFactory factory_;
  std::unique_ptr<BT::Tree> tree_;
  std::unique_ptr<BT::Groot2Publisher> groot_;
  std::unique_ptr<StageLogger> stage_logger_;

  rclcpp::Publisher<std_msgs::msg::String>::SharedPtr status_pub_;
  rclcpp::Subscription<std_msgs::msg::String>::SharedPtr mode_sub_;
  rclcpp::Subscription<mavros_msgs::msg::State>::SharedPtr state_sub_;
  rclcpp::TimerBase::SharedPtr timer_;

  bool auto_mode_ = false;
  bool waiting_ = false;
  bool done_ = false;
  bool armed_ = false;
  bool connected_ = false;
  bool require_armed_ = true;
  bool warned_arm_ = false;
  std::chrono::steady_clock::time_point auto_since_;
  std::string current_stage_;
  std::string last_status_;
};

}  // namespace banyu_bt

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);

  auto node = std::make_shared<rclcpp::Node>("bt_runner");
  auto params = banyu_bt::loadRuntimeParams(*node);
  auto ctx = std::make_shared<banyu_bt::MissionContext>(node.get(), params);

  banyu_bt::BtRunner runner(node, params, ctx);
  runner.setup();

  rclcpp::executors::SingleThreadedExecutor executor;
  executor.add_node(node);
  executor.spin();

  rclcpp::shutdown();
  return 0;
}
