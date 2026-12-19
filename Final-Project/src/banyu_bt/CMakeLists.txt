cmake_minimum_required(VERSION 3.8)
project(banyu_bt)

if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(CMAKE_COMPILER_IS_GNUCXX OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

find_package(ament_cmake REQUIRED)
find_package(rclcpp REQUIRED)
find_package(ament_index_cpp REQUIRED)
find_package(behaviortree_cpp REQUIRED)
find_package(geometry_msgs REQUIRED)
find_package(std_msgs REQUIRED)
find_package(sensor_msgs REQUIRED)
find_package(mavros_msgs REQUIRED)
find_package(tf2_msgs REQUIRED)

add_library(banyu_bt_nodes STATIC
  src/mission_context.cpp
  src/motion_nodes.cpp
  src/vision_nodes.cpp
  src/servo_nodes.cpp
  src/depth_nodes.cpp
)

target_include_directories(banyu_bt_nodes PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

ament_target_dependencies(banyu_bt_nodes PUBLIC
  rclcpp
  ament_index_cpp
  behaviortree_cpp
  geometry_msgs
  std_msgs
  sensor_msgs
  mavros_msgs
  tf2_msgs
)

add_executable(bt_runner src/bt_runner.cpp)
target_link_libraries(bt_runner PRIVATE banyu_bt_nodes)
ament_target_dependencies(bt_runner PUBLIC rclcpp behaviortree_cpp mavros_msgs)

install(TARGETS bt_runner
  DESTINATION lib/${PROJECT_NAME}
)

install(DIRECTORY include/
  DESTINATION include
)

install(DIRECTORY trees config launch
  DESTINATION share/${PROJECT_NAME}
)

ament_export_include_directories(include)
ament_export_dependencies(
  rclcpp
  ament_index_cpp
  behaviortree_cpp
  geometry_msgs
  std_msgs
  sensor_msgs
  mavros_msgs
  tf2_msgs
)
ament_package()
