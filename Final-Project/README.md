## IDENTITAS DIRI
Nama: Leonardy Malvin
NRP: 5024261039
Departemen: Teknik Komputer

## SYSTEM ARCHITECTURE

## DEPEDENCY
### Sistem Operasi & Simulator
- Ubuntu 24.04 LTS
- ROS 2 Jazzy Jalisco
- Gazebo Harmonic (gz-sim)
### Flight Controller & MAVLink
- ArduPilot / ArduSub SITL
- ardupilot_gazebo plugin
- MAVROS
### Paket ROS 2
- ros_gz_sim & ros_gz_bridge
- xacro & robot_state_publisher
- behaviortree_cpp
- simple_launch
- image_transport, compressed_image_transport, cv_bridge
- joy
- rqt_image_view
- Paket pesan standar: rclcpp, rclpy, ament_cmake, ament_index_cpp, std_msgs, sensor_msgs, geometry_msgs, tf2_msgs, mavros_msgs
### Library Python & Computer Vision
- Python 3.12
- ultralytics
- opencv-python
- numpy
### Opsional
- **Groot2** (monitoring & visualisasi live BehaviorTree melalui port `1667`)


## INSTALL & BUILD
1. Install ros2, dan library python serta dataset untuk mavros dengan menjalankan:
    ```bash
    sudo apt update
    sudo apt install -y \
    ros-jazzy-ros-gz-sim \
    ros-jazzy-ros-gz-bridge \
    ros-jazzy-mavros \
    ros-jazzy-mavros-extras \
    ros-jazzy-behaviortree-cpp \
    ros-jazzy-xacro \
    ros-jazzy-robot-state-publisher \
    ros-jazzy-image-transport \
    ros-jazzy-compressed-image-transport \
    ros-jazzy-cv-bridge \
    ros-jazzy-joy \
    ros-jazzy-rqt-image-view \
    ros-jazzy-simple-launch

    # dataset geografis untuk MAVROS
    sudo /opt/ros/jazzy/lib/mavros/install_geographiclib_datasets.sh

    # library python untuk computer vision
    pip install ultralytics opencv-python numpy
    ```
2. Install Ardusub SITL (Pixhawk Virtual) dengan menjalankan:
    ```bash
    cd ~
    git clone --recurse-submodules https://github.com/ArduPilot/ardupilot.git
    cd ardupilot
    Tools/environment_install/install-prereqs-ubuntu.sh -y
    . ~/.profile
    ```

## HOW TO RUN
1. Lakukan git clone terlebih dahulu untuk mengcopy folder pada repository

    ```bash
    git clone https://github.com/Leonardy2227/C10InternshipBanyubramanta_Leonardy-Malvin.git
    ```
2. Masuk ke dalam folder tersebut, dan masuk ke folder Final_Project
    ```bash
    cd ~/C10InternshipBanyubramanta_Leonardy-Malvin/Final_Project
    ```
3. Buka 2 terminal, lalu jalankan colcon build dan source setup bash di masing masing terminal
    ```bash
    colcon build
    source install/setup.bash

4. Jalankan simulator gazebo pada terminal 1
    ```bash
    ros2 launch banyu_description sim.launch.py
    ```
5. Jalankan teleop key pada terminal 2
    ```bash
    ros2 launch banyu_description teleop.launch.py
    ```
6. Buka terminal 3 dan jalankan mavros
    ```bash
    ros2 launch mavros apm.launch fcu_url:=udp://127.0.0.1:14550@14555
    ```
7. Buka terminal 4 dan jalankan ros2 joynode
    ```bash
    ros2 run joy joy_node
    ```
8. Pindah ke folder ardusub lalu jalankan pixhawk virtual
    ```bash
    cd ~/ardupilot/ArduSub
    sim_vehicle.py -v ArduSub -f vectored --model JSON -L RATBeach
    ```

Setelah semua perintah dijalankan menggunakan 5 terminal, colokkan controller xbox ke laptop dan simulasi sudah bisa dimainkan. Lalu, apabila ingin melihat pov camera di robot pada simulasi jalankan:
```bash
ros2 run rqt_image_view rqt_image_view
```
Lalu pilih topic ```/bottom_camera/image_raw``` untuk melihat pov camera bawah, atau pilih topic ```/front_camera/image_raw``` untuk melihat pov camera depan. Apabila topic tidak muncul, jalankan rqt bersamaan dengan topicnya secara langsung
```bash
ros2 run rqt_image_view rqt_image_view /bottom_camera/image_raw #camera bawah
```
```bash
ros2 run rqt_image_view rqt_image_view /front_camera/image_raw #camera atas
```

Ada pun beberapa topic yang menampilkan hasil dari yolo detector, yaitu ```/qr/debug_image```, ```/pipe/debug_image```, ```/huruf/debug_image```, atau untuk lebih jelasnya berikut adalah tabel list topic untuk rqt
|          Topic           |                  Fungsi                |
|--------------------------|----------------------------------------|
| /front_camera/image_raw  | POV kamera bawah                       |
| /bottom_camera/image_raw | POV kamera atas                        |
| /qr/debug_image          | POV kamera bawah + hasil qr detector   |
| /pipe/debug_image        | POV kamera atas + hasil pipa detector  |
| /huruf/debug_image       | POV kamera atas + hasil huruf detector |

### Kontrol Robot
Untuk mengendalikan robot pada simulasi dengan Xbox360, silahkan gunakan panduan dibawah ini:
| Tombol / Axis | Fungsi |
|---|---|
| Start | Arm ROV |
| Back | Disarm ROV |
| LT atau RT | Robot memasukki mode Autonomous |
| A | Keluar dari mode AUTO kembali ke MANUAL |
| B | Mode STABILIZE |
| X | Mode ALT_HOLD |
| LB | Tilt gripper turun |
| RB | Tilt gripper naik |
| Y | Set gripper ke posisi awal |
| D-pad Atas | Tutuo capit |
| D-pad Bawah | Buka capit |
| D-pad Kanan | Masuk ke mode slow (pergerakan robot menjadi lambat) |

## ALL PACKAGE
Workspace ini terdiri dari 3 package utama di dalam folder `src/`:

### 1. banyu_description (`ament_cmake`)
Package ini berisi world simulasi gazebo beserta elemen atau objek seperti pipa, payload, dan lainnya serta termasuk robot ROV. Dalam package ini, juga terdapat file yang berfungsi untuk menerjemahkan data dari joystick agar bisa diterima oleh ardusub. Selain itu, package ini berfungsi untuk menjalankan simulasi dan teleop (melalui executeable launch)
- urdf/:
    - vaquita.xacro: model atau design 3d dari robot ROV
    - gripper.xacro: gripper dengan capit 2 jari horizontal serta memiliki servo tilt dan plugin `DetachableJoint` untuk mengunci payload
    - SDF objek kolam: `kolam_kki.sdf`, `payload.sdf`, `comp_pipe.sdf`, `backdrop_hitam.sdf`, dll
- meshes/rov/: 
    - model 3D dari CAD
- worlds/: 
    - Berisikan `world.sdf` yang merupakan kolam untuk simulasi
- launch/`:
  - sim.launch.py: menjalankan Gazebo, ros_gz_bridge, kompresi gambar, spawn kolam/pipa/payload/ROV, dan sim_suction_manager
  - teleop.launch.py: menjalankan joy_node, joy_to_mavros, bt_runner, serta 3 node banyu_vision
  - sim_autonomous.launch.py: skenario simulasi otonom langsung di hook dinding + ArduSub SITL
- scripts/:
  - joy_to_mavros.py: berfungsi untuk menerjemahkan input controller ke `/mavros/rc/override`, mengatur arming/disarm, mengganti mode menjadi MANUAL atau AUTO, dan control manual gripper.
  - sim_suction_manager.py: berfungsi memvalidasi jarak mulut capit ke payload sebelum di joint

### 2. banyu_vision (`ament_python`)
Package ini persepsi dengan menggunakan YOLOv8 dan OpenCV untuk mendeteksi target dari kamera depan dan bawah serta untuk decode QR code
- qr_detection: untuk mendeteksi dan men-decode QR code dari `/bottom_camera/image_raw`, lalu mengpublish topic berupa `/qr/detection`, `/qr/result`, dan `/qr/debug_image`.
- pipe_detection: untuk mendeteksi pipa vertikal dari `/front_camera/image_raw` menggunakan YOLOv8, lalu mengpublish topic `/pipe/detection` dan `/pipe/debug_image`.
- letter_detection: mendeteksi huruf target hasil decode dari `/front_camera/image_raw`, lalu mengpublish topic `/letter/detection`, `/letter/result`, dan `/letter/debug_image`.

### 3. banyu_bt (`ament_cmake` — BehaviorTree.CPP v4)
Package ini berisikan behavior tree untuk sistem autonomous berbasis
- src/bt_runner.cpp: node utama yang berisi `misi_auto.xml`, menjalankan tick `20 Hz` saat `/mode == AUTO` dan ROV sudah *armed*, serta mengaktifkan Groot2 publisher (port `1667`).
- Node kustom BehaviorTree:
  - `motion_nodes.cpp`: untuk mengontrol gerakan dasar seperti maju mundur atas bawah dan mengatur putaran heading, serta docking
  - `depth_nodes.cpp`: untuk mengecek kedalaman dan menyimpan kedalaman tersebut pengecekan & kontrol kedalaman
  - `vision_nodes.cpp`: untuk mengontrol perception state apakah sudah terdeteksi atau belum dan mengontrol docking (align) 
  - `servo_nodes.cpp`: mengontrol gerakan capit seperti tilt, dan gerakan membuka / menutup serta konfirmasi gripper apakah sudah berhasil mencapit payload atau belum
- trees/misi_auto.xml: berisikan struktur lengkap dari misi dengan 6 tahap
- config/bt_params.yaml: seluruh parameter tunning untuk bt_runner, qr_detector, pipe_detector, dan letter_detector
- launch/bt_mission.launch.py: launch file standalone untuk menjalankan `bt_runner`.

## VISION / PERCEPTION
Disini, saya melakukan training robot untuk mengenali huruf A, QR code, dan pipa, dengan rincian sebagai berikut:
### Huruf A: 
- Dataset: 54 gambar
- Dokumentasi: <img width="1920" height="1920" alt="train_batch2" src="https://github.com/user-attachments/assets/a8979c12-3596-4a08-9b53-740288d23aa7" />

- Hasil confusion matrix:<img width="3000" height="2250" alt="confusion_matrix" src="https://github.com/user-attachments/assets/8aaa71eb-e5a0-4388-ae0b-f4d387b69284" />


### QR code: 
- Dataset: 40 gambar
- Dokumentasi: <img width="1920" height="1920" alt="train_batch2" src="https://github.com/user-attachments/assets/50c437bc-fb03-4359-a661-ec8aa3ba87f8" />

- Hasil confusion matrix:<img width="3000" height="2250" alt="confusion_matrix" src="https://github.com/user-attachments/assets/0144f651-ddd8-4617-9b0d-c86e1582dfcc" />


### Pipa:
- Dataset: 51 gambar
- Dokumentasi:     <img width="1920" height="1920" alt="train_batch2" src="https://github.com/user-attachments/assets/4aa6fdd3-df7d-402e-a400-454f3e663668" />

- Hasil confusion matrix: <img width="3000" height="2250" alt="confusion_matrix" src="https://github.com/user-attachments/assets/d7284a1d-5585-41b3-8c41-ef337550e668" />


## BEHAVIOR TREE
Algortima secara garis besar:
1. Robot akan berputar 90 derajat sambil melakukan docking agar align terhadap pipa
2. Bergerak mundur (sambil mempertahankan align) sampai mendeteksi adanya qr code dan berhasil decode isi QR code tersebut lalu berhenti 
3. Berputar 90 derajat ke arah kanan
4. Setelah berputar, robot akan melihat dan mendeteksi pipa lagi, kemudian robot akan menggeser ke arah kiri/kanan agar sejajar dengan pipa (align)
5. Lalu robot akan bergerak mundur sampai berhasil mendeteksi qr code
6. Melakukan docking agar align dengan qr code tersebut
7. Bergerak maju dan menjepit / mencengkram payload
8. Robot bergerak ke arah dan berputar ke arah kiri mencari huruf A
9. Setelah mendeteksi huruf A robot akan berusaha menposisikan dirinya agar huruf A berada dengan skala 40 60 pada layar
10. Melakukan docking terhadap pipa disamping huruf A agar align dengan pipa tersebut
11. Bergerak maju secara perlahan hingga pipa tidak terdeteksi lagi
12. Bergerak maju hingga mentok / sampai di ujung
13. Bergerak mundur perlahan selama 1 detikan lebih
14. Melepas payload

## DOCUMENTATION
Tampilan Simulasi + Robot ROV:
<img width="1920" height="1080" alt="image" src="https://github.com/user-attachments/assets/7bd1c14a-1546-4fb0-acf6-3556456d6875" />

Video testing robot (manual):
https://drive.google.com/file/d/1ArweoGHBzvYfUOYAkXKiecVXoNBBGXsE/view?usp=sharing

Video testing robot (autonomous):
https://drive.google.com/file/d/1g4TEtNu1Is70ueotuJCDVFc32yZ8D2Z9/view?usp=sharing
