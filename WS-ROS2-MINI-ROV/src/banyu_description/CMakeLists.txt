cmake_minimum_required(VERSION 3.8)
project(banyu_description)

find_package(ament_cmake REQUIRED)

install(
  DIRECTORY
    config
    launch
    meshes
    urdf
    worlds
  DESTINATION share/${PROJECT_NAME}
)

install(
  PROGRAMS
    scripts/sim_suction_manager.py
    scripts/joy_to_mavros.py
  DESTINATION lib/${PROJECT_NAME}
)

ament_package()
