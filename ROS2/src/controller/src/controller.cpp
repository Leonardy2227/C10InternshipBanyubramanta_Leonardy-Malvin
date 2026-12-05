#include <cmath>
#include <memory>
#include <string>

#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/joy.hpp"
#include "geometry_msgs/msg/twist.hpp"

using std::placeholders::_1;

class Controller : public rclcpp::Node
{
public:
  Controller()
  : Node("controller"), armed_(false), prev_start_(false)
  {
    // parameter, bisa diubah tanpa compile ulang
    deadzone_  = this->declare_parameter("deadzone", 0.1);
    max_lin_   = this->declare_parameter("max_linear", 1.0);
    max_ang_   = this->declare_parameter("max_angular", 1.0);

    publisher_ = this->create_publisher<geometry_msgs::msg::Twist>("cmd_vel", 10);
    subcription_ = this->create_subscription<sensor_msgs::msg::Joy>(
      "joy", 10, std::bind(&Controller::joy_callback, this, _1));

    RCLCPP_INFO(this->get_logger(), "Controller ready (DISARMED), tekan Start untuk mode ARM.");
  }

private:
  double dz(double v) const { return std::fabs(v) < deadzone_ ? 0.0 : v; }

  void joy_callback(const sensor_msgs::msg::Joy & msg)
  { 
    if (msg.axes.size() < 5 || msg.buttons.size() < 8) return;

    bool start = msg.buttons[7];
    if (start && !prev_start_) {
      armed_ = !armed_;
      RCLCPP_WARN(this->get_logger(), armed_ ? "ARMED" : "DISARMED");
    }
    prev_start_ = start;

    geometry_msgs::msg::Twist cmd;
    if (armed_) {
      double lt = (1.0 - msg.axes[2]) / 2.0;
      double rt = (1.0 - msg.axes[5]) / 2.0;

      cmd.linear.x  = dz(msg.axes[1]) * max_lin_;
      cmd.linear.y  = dz(msg.axes[0]) * max_lin_;
      cmd.linear.z  = dz(msg.axes[4]) * max_lin_;

      cmd.angular.z = (msg.buttons[4] - msg.buttons[5]) * max_ang_;
      cmd.angular.x = dz(rt - lt) * max_ang_;

      if (msg.axes.size() > 7) cmd.angular.y = msg.axes[7] * max_ang_;
    }

    std::string status = armed_ ? describe(cmd) : "DISARMED (tekan Start untuk arm)";
    if (status != last_status_) {
      RCLCPP_INFO(this->get_logger(), "Robot %s", status.c_str());
      last_status_ = status;
    }

    publisher_->publish(cmd);
  }

  std::string describe(const geometry_msgs::msg::Twist & c) const
  {
    std::string s;
    auto add = [&s](const std::string & t) {
      if (!s.empty()) s += " + ";
      s += t;
    };

    if (c.linear.x > 0)  add("bergerak maju");
    if (c.linear.x < 0)  add("bergerak mundur");
    if (c.linear.y > 0)  add("bergerak ke kiri");
    if (c.linear.y < 0)  add("bergerak ke kanan");
    if (c.linear.z > 0)  add("bergerak ke atas");
    if (c.linear.z < 0)  add("bergerak ke bawah");
    if (c.angular.z > 0) add("berputar ke kiri (yaw)");
    if (c.angular.z < 0) add("berputar ke kanan (yaw)");
    if (c.angular.x > 0) add("roll ke kanan");
    if (c.angular.x < 0) add("roll ke kiri");
    if (c.angular.y > 0) add("pitch menukik");
    if (c.angular.y < 0) add("pitch mendongak");

    return s.empty() ? "Diam" : s;
  }

  rclcpp::Subscription<sensor_msgs::msg::Joy>::SharedPtr subcription_;
  rclcpp::Publisher<geometry_msgs::msg::Twist>::SharedPtr publisher_;
  bool armed_, prev_start_;
  double deadzone_, max_lin_, max_ang_;
  std::string last_status_;
};

int main(int argc, char * argv[])
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<Controller>());
  rclcpp::shutdown();
  return 0;
}