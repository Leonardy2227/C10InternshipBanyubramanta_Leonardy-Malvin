"""Launch bt_runner beserta detektor QR & huruf (opsional)."""
from ament_index_python.packages import get_package_share_directory
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument
from launch.conditions import IfCondition
from launch.substitutions import LaunchConfiguration
from launch_ros.actions import Node


def generate_launch_description():
    share = get_package_share_directory('banyu_bt')
    params_file = share + '/config/bt_params.yaml'

    args = [
        DeclareLaunchArgument(
            'tree_id', default_value='MisiAuto',
            description='ID BehaviorTree yang dijalankan'),
        DeclareLaunchArgument(
            'tree_file', default_value='',
            description='Path XML lain; kosong = share/banyu_bt/trees/misi_auto.xml'),
        DeclareLaunchArgument('tick_hz', default_value='20.0'),
        DeclareLaunchArgument('groot2_port', default_value='1667'),
        DeclareLaunchArgument(
            'auto_start_delay_s', default_value='0.5',
            description='Jeda setelah AUTO diterima sebelum tick pertama'),
        DeclareLaunchArgument(
            'start_vision', default_value='true',
            description='Jalankan qr_detector dan letter_detector'),
        DeclareLaunchArgument(
            'require_armed', default_value='true',
            description='BT mulai setelah /mavros/state armed=true'),
        DeclareLaunchArgument('use_sim_time', default_value='true'),
    ]

    bt_runner = Node(
        package='banyu_bt',
        executable='bt_runner',
        name='bt_runner',
        output='screen',
        parameters=[
            params_file,
            {
                'tree_id': LaunchConfiguration('tree_id'),
                'tree_file': LaunchConfiguration('tree_file'),
                'tick_hz': LaunchConfiguration('tick_hz'),
                'groot2_port': LaunchConfiguration('groot2_port'),
                'auto_start_delay_s': LaunchConfiguration('auto_start_delay_s'),
                'require_armed': LaunchConfiguration('require_armed'),
                'use_sim_time': LaunchConfiguration('use_sim_time'),
            },
        ],
    )

    qr_detector = Node(
        package='banyu_vision',
        executable='qr_detection',
        name='qr_detector',
        output='screen',
        condition=IfCondition(LaunchConfiguration('start_vision')),
        parameters=[params_file,
                    {'use_sim_time': LaunchConfiguration('use_sim_time')}],
    )

    letter_detector = Node(
        package='banyu_vision',
        executable='letter_detection',
        name='letter_detector',
        output='screen',
        condition=IfCondition(LaunchConfiguration('start_vision')),
        parameters=[params_file,
                    {'use_sim_time': LaunchConfiguration('use_sim_time')}],
    )

    pipe_detector = Node(
        package='banyu_vision',
        executable='pipe_detection',
        name='pipe_detector',
        output='screen',
        condition=IfCondition(LaunchConfiguration('start_vision')),
        parameters=[params_file,
                    {'use_sim_time': LaunchConfiguration('use_sim_time')}],
    )

    return LaunchDescription(args + [bt_runner, qr_detector, letter_detector, pipe_detector])
