import sys
if sys.prefix == '/usr':
    sys.real_prefix = sys.prefix
    sys.prefix = sys.exec_prefix = '/home/leonardy/C10InternshipBanyubramanta_Leonardy-Malvin/Final-Project/install/banyu_vision'
