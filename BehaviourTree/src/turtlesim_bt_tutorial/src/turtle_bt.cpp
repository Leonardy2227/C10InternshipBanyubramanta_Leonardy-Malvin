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

int main(int argc, char** argv)
{
  rclcpp::init(argc, argv);
  auto node = std::make_shared<rclcpp::Node>("turtle_bt_runner");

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
