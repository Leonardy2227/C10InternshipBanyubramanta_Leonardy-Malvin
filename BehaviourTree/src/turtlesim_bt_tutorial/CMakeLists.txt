cmake_minimum_required(VERSION 3.8)
project(turtlesim_bt_tutorial)

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(rclcpp_action REQUIRED)
find_package(ament_index_cpp REQUIRED)
find_package(behaviortree_cpp REQUIRED)
find_package(behaviortree_ros2 REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(std_msgs REQUIRED)
find_package(turtlesim REQUIRED)

add_executable(basic_bt src/basic_bt.cpp)
ament_target_dependencies(basic_bt PUBLIC
  ament_index_cpp
  behaviortree_cpp
)

add_executable(auv_mission_bt src/auv_mission_bt.cpp)
ament_target_dependencies(auv_mission_bt PUBLIC
  ament_index_cpp
  behaviortree_cpp
  behaviortree_ros2
  geometry_msgs
  rclcpp
  rclcpp_action
  std_msgs
  turtlesim
)

install(TARGETS
  basic_bt
  auv_mission_bt
  DESTINATION lib/${PROJECT_NAME}
)

install(DIRECTORY trees
  DESTINATION share/${PROJECT_NAME}
)

if(BUILD_TESTING)
  find_package(ament_lint_auto REQUIRED)
  set(ament_cmake_copyright_FOUND TRUE)
  set(ament_cmake_cpplint_FOUND TRUE)
  ament_lint_auto_find_test_dependencies()
endif()

ament_package()
