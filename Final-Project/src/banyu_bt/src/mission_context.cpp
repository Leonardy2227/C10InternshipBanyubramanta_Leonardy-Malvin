#include "banyu_bt/mission_context.hpp"

namespace banyu_bt
{

MissionContext::MissionContext(rclcpp::Node * node, const MissionParams & params)
: node_(node), params_(params)
{
  using std::placeholders::_1;

  cmd_pub_ = node_->create_publisher<geometry_msgs::msg::Twist>(params_.cmd_vel_topic, 10);
  servo_pub_ = node_->create_publisher<std_msgs::msg::Float64>(params_.servo_topic, 10);
  tilt_pub_ = node_->create_publisher<std_msgs::msg::Float64>(params_.gripper_tilt_topic, 10);
  attach_pub_ = node_->create_publisher<std_msgs::msg::Empty>(params_.suction_attach_topic, 10);
  detach_pub_ = node_->create_publisher<std_msgs::msg::Empty>(params_.suction_detach_topic, 10);
  set_mode_cli_ = node_->create_client<mavros_msgs::srv::SetMode>(params_.set_mode_service);

  qr_det_sub_ = node_->create_subscription<std_msgs::msg::Float32MultiArray>(
    params_.qr_detection_topic, 10,
    [this](const std_msgs::msg::Float32MultiArray::SharedPtr msg) {
      onDetection(msg, qr);
    });

  letter_det_sub_ = node_->create_subscription<std_msgs::msg::Float32MultiArray>(
    params_.letter_detection_topic, 10,
    [this](const std_msgs::msg::Float32MultiArray::SharedPtr msg) {
      onDetection(msg, letter);
    });

  pipe_det_sub_ = node_->create_subscription<std_msgs::msg::Float32MultiArray>(
    params_.pipe_detection_topic, 10,
    [this](const std_msgs::msg::Float32MultiArray::SharedPtr msg) {
      onDetection(msg, pipe);
    });

  qr_result_sub_ = node_->create_subscription<std_msgs::msg::String>(
    params_.qr_result_topic, 10, std::bind(&MissionContext::onQrResult, this, _1));

  imu_sub_ = node_->create_subscription<sensor_msgs::msg::Imu>(
    params_.imu_topic, rclcpp::SensorDataQoS(),
    std::bind(&MissionContext::onImu, this, _1));

  depth_sub_ = node_->create_subscription<std_msgs::msg::Float64>(
    params_.depth_topic, rclcpp::SensorDataQoS(),
    std::bind(&MissionContext::onDepth, this, _1));

  vehicle_pose_sub_ = node_->create_subscription<tf2_msgs::msg::TFMessage>(
    params_.vehicle_pose_topic, 10,
    std::bind(&MissionContext::onVehiclePose, this, _1));

  rclcpp::QoS attached_qos(1);
  attached_qos.reliable().transient_local();
  attached_sub_ = node_->create_subscription<std_msgs::msg::Bool>(
    params_.gripper_attached_topic, attached_qos,
    [this](const std_msgs::msg::Bool::SharedPtr msg) {
      gripper_attached_ = msg->data;
    });

  if (params_.servo_backend != "gazebo") {
    RCLCPP_WARN(
      node_->get_logger(),
      "servo_backend='%s' tidak diimplementasikan; ServoSet tetap memakai Gazebo di %s.",
      params_.servo_backend.c_str(), params_.servo_topic.c_str());
  }

  RCLCPP_INFO(
    node_->get_logger(),
    "MissionContext: cmd=%s qr_det=%s pipe_det=%s letter_det=%s servo=%s tilt=%s imu=%s depth=%s",
    params_.cmd_vel_topic.c_str(), params_.qr_detection_topic.c_str(),
    params_.pipe_detection_topic.c_str(), params_.letter_detection_topic.c_str(),
    params_.servo_topic.c_str(), params_.gripper_tilt_topic.c_str(),
    params_.imu_topic.c_str(), params_.depth_topic.c_str());
}

void MissionContext::publishCmd(double surge, double sway, double heave, double yaw)
{
  geometry_msgs::msg::Twist msg;
  msg.linear.x = std::clamp(surge, -1.0, 1.0);
  msg.linear.y = std::clamp(sway, -1.0, 1.0);
  msg.linear.z = std::clamp(heave, -1.0, 1.0);
  msg.angular.x = 0.0;
  msg.angular.y = 0.0;
  msg.angular.z = std::clamp(yaw, -1.0, 1.0);
  cmd_pub_->publish(msg);
}

void MissionContext::publishZero()
{
  publishCmd(0.0, 0.0, 0.0, 0.0);
}

void MissionContext::setServo(double angle)
{
  servo_pub_->publish(std_msgs::msg::Float64().set__data(angle));
}

void MissionContext::setTilt(double angle)
{
  tilt_pub_->publish(std_msgs::msg::Float64().set__data(angle));
}

bool MissionContext::saveDepth()
{
  if (!depth_.has_value()) {
    return false;
  }
  saved_depth_ = *depth_;
  return true;
}

bool MissionContext::saveYaw()
{
  if (!yaw_.has_value()) {
    return false;
  }
  saved_yaw_ = *yaw_;
  return true;
}

void MissionContext::attachPayload()
{
  attach_pub_->publish(std_msgs::msg::Empty());
  RCLCPP_INFO(node_->get_logger(), "Perintah GRIP/ATTACH dikirim.");
}

void MissionContext::detachPayload()
{
  detach_pub_->publish(std_msgs::msg::Empty());
  RCLCPP_INFO(node_->get_logger(), "Perintah DETACH/LEPAS payload dikirim.");
}

bool MissionContext::isSetModeReady() const
{
  return set_mode_cli_->service_is_ready();
}

rclcpp::Client<mavros_msgs::srv::SetMode>::SharedFuture MissionContext::setFlightModeAsync(
  const std::string & mode)
{
  auto req = std::make_shared<mavros_msgs::srv::SetMode::Request>();
  req->base_mode = 0;
  req->custom_mode = mode;
  return set_mode_cli_->async_send_request(req).future.share();
}

void MissionContext::reset()
{
  qr.reset();
  letter.reset();
  pipe.reset();
  qr_text.clear();
  saved_depth_.reset();
  saved_yaw_.reset();
}

void MissionContext::onDetection(
  const std_msgs::msg::Float32MultiArray::SharedPtr msg, DetectionTracker & tracker)
{
  DetectionFrame f;
  if (msg->data.size() >= 8) {
    f.visible = msg->data[0] > 0.5f;
    f.cx = msg->data[1];
    f.cy = msg->data[2];
    f.w = msg->data[3];
    f.h = msg->data[4];
    f.img_w = static_cast<int>(msg->data[5]);
    f.img_h = static_cast<int>(msg->data[6]);
    f.conf = msg->data[7];
    if (f.w <= 0.0 || f.h <= 0.0) {
      f.visible = false;
    }
  }
  tracker.update(f);
}

void MissionContext::onImu(const sensor_msgs::msg::Imu::SharedPtr msg)
{
  const auto & q = msg->orientation;
  const double norm = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
  if (norm < 0.5) {
    return;
  }
  yaw_ = std::atan2(
    2.0 * (q.w * q.z + q.x * q.y),
    1.0 - 2.0 * (q.y * q.y + q.z * q.z));
}

void MissionContext::onDepth(const std_msgs::msg::Float64::SharedPtr msg)
{
  depth_ = msg->data;
}

void MissionContext::onQrResult(const std_msgs::msg::String::SharedPtr msg)
{
  if (!msg->data.empty() && msg->data != qr_text) {
    qr_text = msg->data;
    RCLCPP_INFO(node_->get_logger(), "QR decoded: '%s'", qr_text.c_str());
  }
}

void MissionContext::onVehiclePose(const tf2_msgs::msg::TFMessage::SharedPtr msg)
{
  if (msg->transforms.empty()) {
    return;
  }
  const auto * chosen = &msg->transforms[0];
  for (const auto & t : msg->transforms) {
    if (t.child_frame_id == "vaquita" || t.child_frame_id == "base_link" ||
        (t.child_frame_id.size() > 11 &&
         t.child_frame_id.compare(t.child_frame_id.size() - 11, 11, "::base_link") == 0))
    {
      chosen = &t;
      break;
    }
  }
  const auto & tr = chosen->transform.translation;
  const auto & q = chosen->transform.rotation;
  const double norm = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
  if (norm < 0.5) {
    return;
  }
  VehiclePoseXY p;
  p.x = tr.x;
  p.y = tr.y;
  p.yaw = std::atan2(
    2.0 * (q.w * q.z + q.x * q.y),
    1.0 - 2.0 * (q.y * q.y + q.z * q.z));
  pose_xy_ = p;
}

}  // namespace banyu_bt
