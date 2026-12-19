import sys
if sys.prefix == '/usr':
    sys.real_prefix = sys.prefix
    sys.prefix = sys.exec_prefix = '/home/leonardy/WS-ROS2-MINI-ROV/install/banyu_vision'
