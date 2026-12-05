#include <chrono>
#include <cstdlib>
#include <memory>

#include "rclcpp/rclcpp.hpp"
#include "interfaces/srv/add.hpp"

using namespace std::chrono_literals;

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);

  if (argc != 3) {
    RCLCPP_INFO(rclcpp::get_logger("rclcpp"), "Usage: ros2 run calculator client <a> <b>");
    rclcpp::shutdown();
    return 1;
  }

  std::shared_ptr<rclcpp::Node> node = rclcpp::Node::make_shared("add_client");
  rclcpp::Client<interfaces::srv::Add>::SharedPtr client =
    node->create_client<interfaces::srv::Add>("add");

  auto req = std::make_shared<interfaces::srv::Add::Request>();
  req->a = std::atoi(argv[1]);
  req->b = std::atoi(argv[2]);

  while (!client->wait_for_service(1s)) {
    if (!rclcpp::ok()) {
      RCLCPP_ERROR(node->get_logger(), "Terminated while waiting for service.");
      return -1;
    }
    RCLCPP_INFO(node->get_logger(), "Waiting for service...");
  }

  auto res = client->async_send_request(req);

  if (rclcpp::spin_until_future_complete(node, res) == rclcpp::FutureReturnCode::SUCCESS) {
    RCLCPP_INFO(node->get_logger(), "Sum: %d", res.get()->sum);
  } else {
    RCLCPP_ERROR(node->get_logger(), "Failed to call service.");
  }

  rclcpp::shutdown();
  return 0;
}