#include <iostream>
#include <string>

#include <ament_index_cpp/get_package_share_directory.hpp>
#include <behaviortree_cpp/bt_factory.h>

class ApproachObject : public BT::SyncActionNode
{
public:
  ApproachObject(const std::string& name, const BT::NodeConfig& config)
    : BT::SyncActionNode(name, config)
  {
  }

  static BT::PortsList providedPorts()
  {
    return {};
  }

  BT::NodeStatus tick() override
  {
    std::cout << "ApproachObject: " << this->name() << std::endl;
    return BT::NodeStatus::SUCCESS;
  }
};

BT::NodeStatus CheckBattery()
{
  std::cout << "[ Battery: OK ]" << std::endl;
  return BT::NodeStatus::SUCCESS;
}

class GripperInterface
{
public:
  GripperInterface() : _open(true)
  {
  }

  BT::NodeStatus open()
  {
    _open = true;
    std::cout << "GripperInterface::open" << std::endl;
    return BT::NodeStatus::SUCCESS;
  }

  BT::NodeStatus close()
  {
    _open = false;
    std::cout << "GripperInterface::close" << std::endl;
    return BT::NodeStatus::SUCCESS;
  }

private:
  [[maybe_unused]] bool _open;
};

int main()
{
  BT::BehaviorTreeFactory factory;

  factory.registerNodeType<ApproachObject>("ApproachObject");

  factory.registerSimpleCondition("CheckBattery", [](BT::TreeNode&) {
    return CheckBattery();
  });

  GripperInterface gripper;
  factory.registerSimpleAction("OpenGripper", [&](BT::TreeNode&) {
    return gripper.open();
  });
  factory.registerSimpleAction("CloseGripper", [&](BT::TreeNode&) {
    return gripper.close();
  });

  const std::string pkg_dir =
      ament_index_cpp::get_package_share_directory("turtlesim_bt_tutorial");
  auto tree = factory.createTreeFromFile(pkg_dir + "/trees/basic_tree.xml");

  tree.tickWhileRunning();

  return 0;
}
