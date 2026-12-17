#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include <ament_index_cpp/get_package_share_directory.hpp>
#include <rclcpp/rclcpp.hpp>

#include <behaviortree_cpp/bt_factory.h>
#include <behaviortree_cpp/loggers/groot2_publisher.h>
#include <behaviortree_ros2/bt_action_node.hpp>
#include <behaviortree_ros2/bt_service_node.hpp>
#include <behaviortree_ros2/bt_topic_pub_node.hpp>
#include <behaviortree_ros2/bt_topic_sub_node.hpp>

#include <geometry_msgs/msg/twist.hpp>
#include <std_msgs/msg/bool.hpp>
#include <std_msgs/msg/float32.hpp>
#include <turtlesim/action/rotate_absolute.hpp>
#include <turtlesim/msg/pose.hpp>
#include <turtlesim/srv/set_pen.hpp>

using namespace BT;

// 1. TOPIC SUBSCRIBER: Check if turtle is inside the safe geofence
class CheckInsideBounds : public RosTopicSubNode<turtlesim::msg::Pose>
{
public:
  CheckInsideBounds(const std::string& name, const NodeConfig& conf,
                    const RosNodeParams& params)
    : RosTopicSubNode<turtlesim::msg::Pose>(name, conf, params)
  {
  }

  static PortsList providedPorts()
  {
    return providedBasicPorts({
        InputPort<double>("margin", 2.0, "Distance kept away from arena walls"),
        OutputPort<double>("escape_theta", "Heading back toward center (rad)"),
    });
  }

  NodeStatus onTick(const std::shared_ptr<turtlesim::msg::Pose>& last_msg) override
  {
    // RosTopicSubNode clears last_msg after each tick; cache the latest pose
    // so ticking faster than the topic rate never loses the current state.
    if (last_msg) {
      cached_pose_ = *last_msg;
    }
    if (!cached_pose_.has_value()) {
      return NodeStatus::SUCCESS;  // Wait until first pose arrives
    }

    double margin = 2.0;
    getInput("margin", margin);

    constexpr double kPi = 3.14159265358979323846;
    const auto& p = cached_pose_.value();
    const double min_xy = margin;
    const double max_xy = 11.08 - margin;
    const double dx = std::cos(p.theta);
    const double dy = std::sin(p.theta);

    // 1. Deep outside the geofence (e.g., teleported past a wall): turn inward
    if (p.x > max_xy + 0.5 && dx > -0.5) {
      setOutput("escape_theta", kPi);
      return NodeStatus::FAILURE;
    }
    if (p.x < min_xy - 0.5 && dx < 0.5) {
      setOutput("escape_theta", 0.0);
      return NodeStatus::FAILURE;
    }
    if (p.y > max_xy + 0.5 && dy > -0.5) {
      setOutput("escape_theta", -kPi / 2.0);
      return NodeStatus::FAILURE;
    }
    if (p.y < min_xy - 0.5 && dy < 0.5) {
      setOutput("escape_theta", kPi / 2.0);
      return NodeStatus::FAILURE;
    }

    // 2. Approaching a geofence edge: snap 90 deg CCW to trace a clean square
    if (p.x >= max_xy && dx > 0.1) {
      setOutput("escape_theta", (p.y >= max_xy) ? kPi : (kPi / 2.0));
      return NodeStatus::FAILURE;
    }
    if (p.y >= max_xy && dy > 0.1) {
      setOutput("escape_theta", (p.x <= min_xy) ? (-kPi / 2.0) : kPi);
      return NodeStatus::FAILURE;
    }
    if (p.x <= min_xy && dx < -0.1) {
      setOutput("escape_theta", (p.y <= min_xy) ? 0.0 : (-kPi / 2.0));
      return NodeStatus::FAILURE;
    }
    if (p.y <= min_xy && dy < -0.1) {
      setOutput("escape_theta", (p.x >= max_xy) ? (kPi / 2.0) : 0.0);
      return NodeStatus::FAILURE;
    }

    return NodeStatus::SUCCESS;
  }

private:
  std::optional<turtlesim::msg::Pose> cached_pose_;
};

// 2. TOPIC PUBLISHER: Push forward velocity command
class DriveForward : public RosTopicPubNode<geometry_msgs::msg::Twist>
{
public:
  DriveForward(const std::string& name, const NodeConfig& conf,
               const RosNodeParams& params)
    : RosTopicPubNode<geometry_msgs::msg::Twist>(name, conf, params)
  {
  }

  static PortsList providedPorts()
  {
    return providedBasicPorts({
        InputPort<double>("speed", 2.0, "Forward linear velocity"),
    });
  }

  bool setMessage(geometry_msgs::msg::Twist& msg) override
  {
    getInput("speed", msg.linear.x);
    msg.angular.z = 0.0;
    return true;
  }
};

// 3. SERVICE CLIENT: Change pen color to visualize mode switches
class SetPenColor : public RosServiceNode<turtlesim::srv::SetPen>
{
public:
  SetPenColor(const std::string& name, const NodeConfig& conf,
              const RosNodeParams& params)
    : RosServiceNode<turtlesim::srv::SetPen>(name, conf, params)
  {
  }

  static PortsList providedPorts()
  {
    return providedBasicPorts({
        InputPort<int>("r", 0, "Red (0-255)"),
        InputPort<int>("g", 255, "Green (0-255)"),
        InputPort<int>("b", 0, "Blue (0-255)"),
        InputPort<int>("width", 3, "Line width"),
    });
  }

  bool setRequest(Request::SharedPtr& request) override
  {
    int r = 0;
    int g = 255;
    int b = 0;
    int width = 3;
    getInput("r", r);
    getInput("g", g);
    getInput("b", b);
    getInput("width", width);

    request->r = static_cast<uint8_t>(r);
    request->g = static_cast<uint8_t>(g);
    request->b = static_cast<uint8_t>(b);
    request->width = static_cast<uint8_t>(width);
    request->off = 0;
    return true;
  }

  NodeStatus onResponseReceived(const Response::SharedPtr&) override
  {
    return NodeStatus::SUCCESS;
  }
};

// 4. ACTION CLIENT: Asynchronously rotate the turtle to a target heading
class RotateTurtle : public RosActionNode<turtlesim::action::RotateAbsolute>
{
public:
  using RosActionNode<turtlesim::action::RotateAbsolute>::onFailure;

  RotateTurtle(const std::string& name, const NodeConfig& conf,
               const RosNodeParams& params)
    : RosActionNode<turtlesim::action::RotateAbsolute>(name, conf, params)
  {
  }

  static PortsList providedPorts()
  {
    return providedBasicPorts({
        InputPort<double>("theta", "Target absolute heading in radians"),
    });
  }

  bool setGoal(Goal& goal) override
  {
    double theta = 0.0;
    if (!getInput("theta", theta)) {
      return false;  // Aborts cleanly if Blackboard port is missing
    }
    goal.theta = static_cast<float>(theta);
    return true;
  }

  NodeStatus onFeedback(const std::shared_ptr<const Feedback> feedback) override
  {
    RCLCPP_DEBUG(logger(), "Remaining rotation: %.2f rad", feedback->remaining);
    return NodeStatus::RUNNING;
  }

  NodeStatus onResultReceived(const WrappedResult& wr) override
  {
    return (wr.code == rclcpp_action::ResultCode::SUCCEEDED)
               ? NodeStatus::SUCCESS
               : NodeStatus::FAILURE;
  }

  NodeStatus onFailure(ActionNodeErrorCode error) override
  {
    RCLCPP_ERROR(logger(), "RotateTurtle failed: %s", toStr(error));
    return NodeStatus::FAILURE;
  }
};

// 5. TOPIC SUBSCRIBER: Emergency stop (kill-switch) condition
class IsEmergencyStop : public RosTopicSubNode<std_msgs::msg::Bool>
{
public:
  IsEmergencyStop(const std::string& name, const NodeConfig& conf,
                  const RosNodeParams& params)
    : RosTopicSubNode<std_msgs::msg::Bool>(name, conf, params)
  {
  }

  static PortsList providedPorts()
  {
    return providedBasicPorts({});
  }

  NodeStatus onTick(const std::shared_ptr<std_msgs::msg::Bool>& last_msg) override
  {
    if (last_msg) {
      estop_active_ = last_msg->data;
    }
    // Default aman (false) sebelum ada pesan masuk.
    return estop_active_ ? NodeStatus::SUCCESS : NodeStatus::FAILURE;
  }

private:
  bool estop_active_ = false;
};

// 6. TOPIC SUBSCRIBER: Battery level condition
class IsBatteryLow : public RosTopicSubNode<std_msgs::msg::Float32>
{
public:
  IsBatteryLow(const std::string& name, const NodeConfig& conf,
               const RosNodeParams& params)
    : RosTopicSubNode<std_msgs::msg::Float32>(name, conf, params)
  {
  }

  static PortsList providedPorts()
  {
    return providedBasicPorts({
        InputPort<double>("max_level", 20.0, "Battery threshold (percent)"),
    });
  }

  NodeStatus onTick(const std::shared_ptr<std_msgs::msg::Float32>& last_msg) override
  {
    if (last_msg) {
      battery_level_ = static_cast<double>(last_msg->data);
    }

    double max_level = 20.0;
    getInput("max_level", max_level);
    return (battery_level_ <= max_level) ? NodeStatus::SUCCESS : NodeStatus::FAILURE;
  }

private:
  double battery_level_ = 100.0;  // Default awal: penuh
};

// 7. TOPIC SUBSCRIBER: Return-to-home condition + heading calculation
class Returntohome : public RosTopicSubNode<turtlesim::msg::Pose>
{
public:
  Returntohome(const std::string& name, const NodeConfig& conf,
               const RosNodeParams& params)
    : RosTopicSubNode<turtlesim::msg::Pose>(name, conf, params)
  {
  }

  static PortsList providedPorts()
  {
    return providedBasicPorts({
        InputPort<double>("home_x", 5.5, "Home X coordinate"),
        InputPort<double>("home_y", 5.5, "Home Y coordinate"),
        InputPort<double>("tol", 0.5, "Distance tolerance to consider 'at home'"),
        OutputPort<double>("home_theta", "Heading toward home (rad)"),
    });
  }

  NodeStatus onTick(const std::shared_ptr<turtlesim::msg::Pose>& last_msg) override
  {
    if (last_msg) {
      cached_pose_ = *last_msg;
    }
    if (!cached_pose_.has_value()) {
      // Belum ada pose: jangan klaim sudah di home.
      return NodeStatus::FAILURE;
    }

    double home_x = 5.5;
    double home_y = 5.5;
    double tol = 0.5;
    getInput("home_x", home_x);
    getInput("home_y", home_y);
    getInput("tol", tol);

    const auto& p = cached_pose_.value();
    const double dx = home_x - p.x;
    const double dy = home_y - p.y;
    const double dist = std::sqrt(dx * dx + dy * dy);

    // Sudah dekat home -> FAILURE agar ReactiveFallback jatuh ke HomeIdle.
    if (dist <= tol) {
      return NodeStatus::FAILURE;
    }

    // Masih jauh -> hitung heading ke home dan lanjutkan branch GoHome.
    setOutput("home_theta", std::atan2(dy, dx));
    return NodeStatus::SUCCESS;
  }

private:
  std::optional<turtlesim::msg::Pose> cached_pose_;
};

int main(int argc, char** argv)
{
  rclcpp::init(argc, argv);
  auto node = std::make_shared<rclcpp::Node>("auv_mission_bt_runner");

  BehaviorTreeFactory factory;

  // Register each node with its default ROS 2 topic/service/action name
  RosNodeParams pose_params{node, "/turtle1/pose"};
  factory.registerNodeType<CheckInsideBounds>("CheckInsideBounds", pose_params);

  RosNodeParams vel_params{node, "/turtle1/cmd_vel"};
  factory.registerNodeType<DriveForward>("DriveForward", vel_params);

  RosNodeParams pen_params{node, "/turtle1/set_pen"};
  factory.registerNodeType<SetPenColor>("SetPenColor", pen_params);

  RosNodeParams rot_params{node, "/turtle1/rotate_absolute"};
  factory.registerNodeType<RotateTurtle>("RotateTurtle", rot_params);

  RosNodeParams estop_params{node, "/emergency_stop"};
  factory.registerNodeType<IsEmergencyStop>("IsEmergencyStop", estop_params);

  RosNodeParams battery_params{node, "/battery_level"};
  factory.registerNodeType<IsBatteryLow>("IsBatteryLow", battery_params);

  RosNodeParams home_params{node, "/turtle1/pose"};
  factory.registerNodeType<Returntohome>("Returntohome", home_params);

  const std::string pkg_dir =
      ament_index_cpp::get_package_share_directory("turtlesim_bt_tutorial");
  auto tree = factory.createTreeFromFile(pkg_dir + "/trees/patrol_tree.xml");

  // Publish live tree state for Groot2 on TCP port 1667
  Groot2Publisher groot_pub(tree, 1667);

  RCLCPP_INFO(node->get_logger(), "Starting Turtle Behavior Tree...");
  while (rclcpp::ok()) {
    tree.tickOnce();
    tree.sleep(std::chrono::milliseconds(10));  // 100 Hz tick loop (outpaces turtlesim's 62.5 Hz action feedback)
  }

  rclcpp::shutdown();
  return 0;
}
