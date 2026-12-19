from setuptools import find_packages, setup

package_name = 'banyu_vision'

setup(
    name=package_name,
    version='0.0.0',
    packages=find_packages(exclude=['test']),
    data_files=[
        ('share/ament_index/resource_index/packages',
            ['resource/' + package_name]),
        ('share/' + package_name, ['package.xml']),
    ],
    install_requires=['setuptools'],
    zip_safe=True,
    maintainer='leonardy',
    maintainer_email='leonardymalvin061995@gmail.com',
    description='TODO: Package description',
    license='TODO: License declaration',
    extras_require={
        'test': [
            'pytest',
        ],
    },
    entry_points={
        'console_scripts': [
            'qr_detection = banyu_vision.qr_detection:main',
            'letter_detection = banyu_vision.letter_detection:main',
            'pipe_detection = banyu_vision.pipe_detection:main',
            'rov_detection = banyu_vision.rov_detection:main',
        ],
    },
)
