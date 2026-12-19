# Gazebo

Bagaimana cara kita mengetest pergerakan dan algoritma program kita jika robotnya belum jadi?

Di materi ini kalian akan belajar simulasi robotik. Disini kita akan menggunakan gazebo simulation, kenapa gazebo? karena gazebo sudah sangat terintegrasi dengan ROS dan juga mendukung untuk environment bawah air.

Karena kita disini menggunakan **ROS2 Jazzy** jadi kita akan menggunakan **Gazebo Harmonic**.

Sebaiknya kalian sudah membaca materi **ROS2**, **Arsitektur**, dan **ArduSub** (terutama bagian SITL) lebih dulu, karena di akhir materi ini kita menyambungkan Gazebo dengan ArduSub SITL dan MAVROS.

## Daftar Isi
- [Gazebo](#gazebo)
  - [Daftar Isi](#daftar-isi)
  - [Instalasi](#instalasi)
    - [Plugin ArduPilot untuk Gazebo (untuk Praktek 2)](#plugin-ardupilot-untuk-gazebo-untuk-praktek-2)
  - [Konsep](#konsep)
    - [World](#world)
    - [Model](#model)
      - [Link](#link)
      - [Joint](#joint)
    - [Plugin](#plugin)
    - [Bridge ke ROS2](#bridge-ke-ros2)
    - [Penulisan](#penulisan)
      - [1. SDF](#1-sdf)
      - [2. URDF](#2-urdf)
      - [3. XACRO](#3-xacro)
  - [Isi Folder Ini](#isi-folder-ini)
  - [Praktek](#praktek)
    - [Praktek 1: World dan Model Sederhana](#praktek-1-world-dan-model-sederhana)
    - [Praktek 2: Robot Lengkap dengan SITL dan MAVROS](#praktek-2-robot-lengkap-dengan-sitl-dan-mavros)
  - [Tugas](#tugas)
  - [Refrensi:](#refrensi)

## Instalasi

Install necessary tools dan Gazebo untuk ROS2 Jazzy:

```bash
sudo apt update
sudo apt install ros-jazzy-ros-gz ros-jazzy-xacro -y
```

Paket `ros-jazzy-ros-gz` sudah membawa **Gazebo Harmonic** beserta **ros_gz_bridge** (penghubung topic Gazebo dengan ROS2) dan **ros_gz_sim** (untuk memunculkan model dari terminal). `xacro` dibutuhkan untuk mengubah file `.xacro` menjadi URDF.

Cek instalasinya:

```bash
source /opt/ros/jazzy/setup.bash
gz sim --version        # harus menampilkan Gazebo Sim, version 8.x (Harmonic)
gz sim -v4 -r shapes.sdf   # contoh world bawaan, harus membuka jendela Gazebo
```

> `ros-jazzy-gz-ros2-control` **tidak** wajib. Paket itu untuk ros2_control, bukan untuk bridge. Kalau belum membutuhkannya, tidak perlu di-install.

### Plugin ArduPilot untuk Gazebo (untuk Praktek 2)
Agar Gazebo bisa dihubungkan dengan ArduSub SITL, kita perlu plugin `ardupilot_gazebo`. Bagian ini hanya dibutuhkan untuk Praktek 2, dan mengasumsikan kalian sudah bisa menjalankan ArduSub SITL (lihat materi ArduSub).

```bash
sudo apt install libgz-sim8-dev rapidjson-dev -y
sudo apt install libopencv-dev libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
  gstreamer1.0-plugins-bad gstreamer1.0-libav gstreamer1.0-gl -y

cd ~
git clone https://github.com/ArduPilot/ardupilot_gazebo
cd ardupilot_gazebo
export GZ_VERSION=harmonic
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=RelWithDebInfo
make -j4
```

Lalu beritahu Gazebo di mana plugin dan model-nya dengan menambahkan ke `~/.bashrc` (ingat materi Linux Part 10):

```bash
echo 'export GZ_SIM_SYSTEM_PLUGIN_PATH=$HOME/ardupilot_gazebo/build:${GZ_SIM_SYSTEM_PLUGIN_PATH}' >> ~/.bashrc
echo 'export GZ_SIM_RESOURCE_PATH=$HOME/ardupilot_gazebo/models:$HOME/ardupilot_gazebo/worlds:${GZ_SIM_RESOURCE_PATH}' >> ~/.bashrc
source ~/.bashrc
```

## Konsep

### World
<img src="../assets/navigation_gate_front.png" alt="world gazebo">

Environment utama, biasanya meliputi area bawah air lengkap dengan buoyancy(daya apung) nya.

Sebuah world adalah satu file SDF yang berisi pengaturan dunia simulasi: tampilan, fisika, gravitasi, cahaya, dan plugin. Contohnya di `worlds/world.sdf` kita, world bernama `kolam`. Bagian pentingnya:

| Bagian | Fungsi |
|---|---|
| `<scene>` | Warna latar dan kabut biru supaya terasa seperti di bawah air |
| `<physics>` | Langkah simulasi, di sini `max_step_size` 0.001 detik |
| `<gravity>` | Gravitasi `0 0 -9.81` |
| `<light>` | Cahaya (matahari) agar kamera bisa "melihat" |
| `<plugin>` | Sistem simulasi yang diaktifkan (lihat tabel di bawah) |

Plugin yang aktif di world kita:

| Plugin | Fungsi |
|---|---|
| `Physics` | Menghitung fisika (gerak, tumbukan) |
| `UserCommands` | Menerima perintah seperti menambah/menghapus model saat simulasi berjalan |
| `SceneBroadcaster` | Mengirim kondisi dunia ke tampilan GUI |
| `Sensors` | Menjalankan sensor yang butuh render (kamera). Memakai `ogre2` |
| `Imu` | Menjalankan sensor IMU |
| `Buoyancy` | Gaya apung. Inilah yang membuat dunia ini "air" |

**Buoyancy di world kita.** Plugin Buoyancy memakai `graded_buoyancy`: kerapatan fluida 1000 kg/m³ (air tawar) di bawah kedalaman 0, dan 1 kg/m³ (hampir udara) di atasnya. Artinya **permukaan air ada di Z = 0**, dan benda yang tenggelam punya Z negatif. Ini sengaja dibuat begitu supaya ArduPilot SITL bisa membaca kedalaman dengan benar dari koordinat Z negatif.

<!-- TODO: kolam_kki.sdf menyebut tembok setinggi 0.9 m dari Z=0 (dasar) sampai Z=0.9 (permukaan), tapi world.sdf menetapkan permukaan air di Z=0. Pastikan pose spawn kolam di launch file sudah menggeser kolam ke bawah (mis. z=-0.9) supaya konsisten, lalu hapus komentar ini. -->

### Model
<img src="../assets/vaquita_visual.png">
<img src="../assets/vaquita_collision.png">

Sebuah model adalah benda di dalam world: robot, kolam, tembok, payload, dll. Satu model tersusun dari **link** yang disambung oleh **joint**. Gambar di atas adalah model robot kita (**vaquita**) dalam dua tampilan: **visual** (yang kita lihat) dan **collision** (bentuk yang dipakai untuk menghitung tumbukan dan daya apung).

#### Link
Link adalah satu bagian padat dari benda. Setiap link punya tiga hal:

| Elemen | Fungsi | Contoh di `vaquita.xacro` |
|---|---|---|
| `<visual>` | Tampilan 3D. Boleh rumit (mesh) | `base_link_2.dae`, hasil ekspor dari Blender |
| `<collision>` | Bentuk untuk fisika. Sebaiknya sederhana | Kotak 0.3 x 0.25 x 0.3 m untuk badan, silinder untuk thruster |
| `<inertial>` | Massa, titik pusat massa, dan inersia | Massa 22.13 kg dengan pusat massa diturunkan ke Z = -0.05 |

Kenapa collision dibuat sederhana, bukan mesh yang sama dengan visual? Ada dua alasan yang tertulis di komentar file kita: mesh rumit sering gagal dihitung volumenya oleh plugin Buoyancy, dan tumbukan antar-mesh lebih berat serta mudah bergetar. Kotak primitif punya volume pasti (0.0225 m³), jadi daya apungnya bisa dihitung.

**Massa dan daya apung adalah "knob" utama robot kita.** Volume kotak 0.0225 m³ memindahkan sekitar 22.5 kg air. Massa robot 22.13 kg, jadi sedikit lebih ringan daripada air yang dipindahkan (apung positif, sekitar +0.3 kgf menurut catatan di file), yang memang cara orang membalast ROV sebelum turun. Pusat massa sengaja diletakkan di bawah pusat apung supaya robot stabil dan tidak terbalik. Kalau robot aslinya ditimbang lain, angka massa inilah yang diubah, bukan gain kontrolernya.

#### Joint
<img src="../assets/vaquita_joint.png">

Joint menyambungkan dua link dan menentukan bagaimana keduanya boleh bergerak. Gambar di atas menunjukkan frame (sumbu XYZ merah, hijau, biru) tiap thruster. Posisi dan arah tiap thruster ditentukan oleh `origin` joint-nya.

| Tipe joint | Artinya | Contoh di robot kita |
|---|---|---|
| `fixed` | Tidak bergerak | Thruster ke badan, IMU, kamera |
| `continuous` | Berputar tanpa batas | Baling-baling thruster (sumbu Z) |
| `revolute` | Berputar dengan batas sudut | `servo_joint` pada suction cup (batas -1.57 sampai 1.57 rad) |
| `prismatic` | Bergeser lurus dengan batas | Jari-jari gripper di `gripper.xacro` |

**Susunan thruster Vaquita.** Ada 6 thruster, dibuat dari satu macro yang dipanggil enam kali dengan posisi dan orientasi berbeda:

- Thruster 1 sampai 4: di keempat sudut, dimiringkan 45 derajat (untuk gerak maju, geser, dan yaw).
- Thruster 5 dan 6: di kiri dan kanan, tegak (untuk naik/turun).

Susunan ini sama dengan frame *vectored* 6 thruster di ArduSub yang kalian pilih di QGC, jadi **frame di Gazebo dan frame di ArduSub harus cocok**.

**Sistem koordinat.** Gazebo memakai X ke depan, Y ke kiri, Z ke atas, sedangkan ArduPilot memakai NED (North, East, Down). Plugin ArduPilot di file kita punya pengaturan `modelXYZToAirplaneXForwardZDown` dan `gazeboXYZToNED` untuk menerjemahkan keduanya.

### Plugin
Plugin adalah "modul tambahan" yang menambahkan perilaku ke world atau model. Kita memanggilnya lewat `filename` (file library-nya) dan `name` (kelas di dalamnya). Plugin yang dipakai robot vaquita:

| Plugin | Fungsi | Pengaturan penting di file kita |
|---|---|---|
| `Thruster` | Menghasilkan gaya dorong dari baling-baling | `thrust_coefficient` 0.02, `fluid_density` 1000, `propeller_diameter` 0.06 |
| `Hydrodynamics` | Hambatan air (drag), linear dan kuadratik | Koefisien seperti `xU`, `xUabsU`. Tanpa hambatan linear, robot meluncur terus lama setelah didorong |
| `PosePublisher` | Mempublikasikan pose seluruh robot | Dipakai oleh manajer suction |
| `ArduPilotPlugin` | Menyambungkan Gazebo dengan ArduPilot SITL lewat UDP | Port FDM `9002` dan `9003`, 6 channel ke 6 thruster |
| `JointPositionController` | Menggerakkan joint ke posisi tertentu | Servo suction cup (topic `/model/vaquita/servo_cmd`) |
| `DetachableJoint` | Menempelkan dan melepas model lain (simulasi pompa suction) | Menempel ke model `payload` lewat topic attach/detach |

**Cara ArduPilotPlugin bekerja.** SITL menghitung output motor untuk tiap channel, lalu mengirimnya ke Gazebo. Di tiap `<control channel="...">`, `offset` dan `multiplier` mengubah output itu menjadi gaya dorong yang dikirim ke topic `cmd_thrust` milik thruster. Sebaliknya, plugin mengirim data IMU dan pose dari Gazebo kembali ke SITL (nama sensornya diatur lewat `imuName`). Jadi Gazebo berperan sebagai "dunia fisik", sedangkan SITL tetap menjadi "otak Pixhawk".

**Sensor.** Sensor di URDF ditulis dalam tag `<gazebo reference="nama_link">`:

| Sensor | Pengaturan | Topic Gazebo |
|---|---|---|
| IMU | 250 Hz | Dibaca langsung oleh ArduPilotPlugin |
| `camera_front` | 640x480, 30 Hz, FOV 1.047 rad | `camera_front/image_raw` |
| `camera_bottom` | 640x480, 30 Hz, FOV 1.047 rad | `camera_bottom/image_raw` |

Kamera bawah menempel pada kepala suction cup, jadi ikut berputar kalau servo digerakkan. Jaga servo di posisi 0 selama kamera dipakai untuk centering.

### Bridge ke ROS2
Topic di Gazebo **tidak otomatis** muncul di ROS2, karena keduanya adalah sistem komunikasi yang berbeda. Penghubungnya adalah **ros_gz_bridge**. Contoh menjembatani gambar kamera depan dari Gazebo ke ROS2:

```bash
ros2 run ros_gz_bridge parameter_bridge \
  /camera_front/image_raw@sensor_msgs/msg/Image[gz.msgs.Image
```

Format argumennya `nama_topic@tipe_ROS@tipe_Gazebo`. Tanda `[` berarti arah **Gazebo ke ROS2**, `]` berarti ROS2 ke Gazebo, dan `@` kedua berarti dua arah. Cek topic yang tersedia di sisi Gazebo dengan:

```bash
gz topic -l
```

Setelah dijembatani, kalian bisa memakai `ros2 topic hz /camera_front/image_raw` atau `rqt_image_view`, dan hasilnya bisa menjadi input untuk node OpenCV/YOLO di materi berikutnya.

### Penulisan
Ada tiga format untuk menulis model di Gazebo.

#### 1. SDF
**SDF (Simulation Description Format)** adalah format asli Gazebo. Bisa menggambarkan **world** maupun **model**, dan plugin ditulis langsung di dalam model. Contoh model sederhana dari kolam kita (potongan):

```xml
<model name="comp_pipe">
  <static>true</static>
  <link name="body">
    <collision name="collision">
      <geometry>
        <mesh><uri>model://banyu_description/meshes/comp_pipe.stl</uri></mesh>
      </geometry>
    </collision>
    <visual name="visual">
      <geometry>
        <mesh><uri>model://banyu_description/meshes/comp_pipe.stl</uri></mesh>
      </geometry>
    </visual>
  </link>
</model>
```

`<static>true</static>` berarti model tidak bergerak (cocok untuk dinding, kolam, rintangan).

#### 2. URDF
**URDF (Unified Robot Description Format)** adalah format standar ROS untuk mendeskripsikan **robot** (bukan world). Struktur dasarnya `<robot>` berisi `<link>` dan `<joint>`. Karena URDF tidak punya tag untuk hal khusus Gazebo, bagian Gazebo (plugin, sensor) dibungkus di tag `<gazebo>`. Saat model dimunculkan, Gazebo menerjemahkan URDF ke SDF secara otomatis.

#### 3. XACRO
**XACRO** adalah URDF yang bisa memakai **macro, variabel, dan include**, supaya tidak menulis hal yang berulang. Di `vaquita.xacro`, keenam thruster ditulis sekali sebagai macro, lalu dipanggil enam kali:

```xml
<xacro:macro name="thruster_macro" params="thruster_id x y z roll pitch yaw">
  <!-- link, joint, dan plugin thruster, memakai ${thruster_id}, ${x}, dst -->
</xacro:macro>

<xacro:thruster_macro thruster_id="1" x="0.13" y="-0.12" z="-0.04" roll="-1.5704" pitch="0.0" yaw="-0.7854" />
<xacro:thruster_macro thruster_id="2" x="0.13" y="0.12"  z="-0.04" roll="1.5704"  pitch="0.0" yaw="0.7854" />
<!-- ...sampai thruster 6 -->
```

Selain macro, `<xacro:include filename="suction.xacro" />` dipakai untuk memasukkan file lain (suction gripper) ke robot.

Ubah XACRO menjadi URDF, lalu cek hasilnya:

```bash
cd Gazebo/urdf
xacro vaquita.xacro -o vaquita.urdf   # file hasil disimpan di folder yang sama (path mesh relatif)
gz sdf -p vaquita.urdf                # melihat hasil terjemahan URDF menjadi SDF
gz sdf -k box.sdf                     # memeriksa apakah sebuah file SDF valid
```

**Ringkasan:**

| | SDF | URDF | XACRO |
|---|---|---|---|
| Untuk | World dan model | Robot | Robot (versi ringkas) |
| Format asli | Gazebo | ROS | Turunan URDF |
| Plugin | Langsung di dalam `<model>` | Di dalam tag `<gazebo>` | Sama seperti URDF |
| Macro/variabel | Tidak | Tidak | Ya |

## Isi Folder Ini

Folder `Gazebo/` berisi model dan world tim kita:

| File | Isi |
|---|---|
| `worlds/world.sdf` | World `kolam` (fisika, cahaya, buoyancy) |
| `urdf/vaquita.xacro` | Robot utama: badan, 6 thruster, IMU, kamera depan dan bawah, plugin ArduPilot |
| `urdf/suction.xacro` | Suction gripper: servo, suction cup, dan pompa (`DetachableJoint`) |
| `urdf/gripper.xacro` | Alternatif gripper dengan dua jari (belum dipakai di robot) |
| `urdf/kolam_kki.sdf` | Model kolam 5 x 5 m |
| `urdf/payload.sdf`, `pipa.sdf`, `comp_pipe.sdf` | Payload dan pipa tempat payload digantung |
| `urdf/wall_qr_A.sdf` sampai `D` | Dinding dengan tekstur QR untuk uji vision |
| `urdf/backdrop_hitam.sdf` | Latar belakang hitam |
| `urdf/box.sdf` | Kotak apung sederhana, cocok untuk latihan |
| `meshes/` | Mesh 3D (`.dae` dan `.stl`) |

Catatan: folder `urdf/` juga berisi file SDF dan XACRO, bukan hanya URDF.

**Penting:** banyak file di sini merujuk ke aset lewat `model://banyu_description/...`. Itu adalah **package ROS2 `banyu_description`** di workspace tim, jadi model-model ini baru termuat penuh kalau dijalankan lewat workspace tersebut. Pengecualiannya `urdf/box.sdf`, yang tidak bergantung pada file lain dan bisa dicoba sendiri.

## Praktek

### Praktek 1: World dan Model Sederhana
Bagian ini bisa dikerjakan tanpa robot, tanpa ArduPilot, dan tanpa workspace tim.

**1. Jalankan world kolam**

```bash
cd Gazebo
gz sim -v4 -r worlds/world.sdf
```

Jendela Gazebo terbuka dengan latar biru kolam. Belum ada model di dalamnya.

**2. Munculkan kotak apung** (terminal lain, sudah `source` ROS2)

```bash
cd Gazebo
ros2 run ros_gz_sim create -world kolam -file "$(pwd)/urdf/box.sdf" -name kotak -z -0.5
```

Kotak muncul pada kedalaman 0.5 m. Amati apa yang terjadi, lalu cocokkan dengan perhitungan: volume kotak 0.4 x 0.3 x 0.2 = 0.024 m³ memindahkan 24 kg air, sedangkan massanya 23 kg.

**3. Beri gaya (gerakkan model dengan perintah)**
Model sederhana tidak punya thruster, tapi kalian bisa mengubah `mass` di `box.sdf` (misalnya 25 kg) lalu memunculkan ulang dan melihat perbedaannya (tenggelam atau mengapung).

**4. Cek topic Gazebo**

```bash
gz topic -l            # daftar semua topic
gz topic -e -t /stats  # melihat statistik waktu simulasi
```

### Praktek 2: Robot Lengkap dengan SITL dan MAVROS
Bagian ini menjalankan robot **vaquita** di Gazebo, dengan **ArduSub SITL** sebagai Pixhawk virtual dan **MAVROS** sebagai penghubung ke ROS2. Prasyaratnya: plugin ArduPilot sudah ter-build (lihat Instalasi), ArduSub SITL sudah terpasang (materi ArduSub), dan workspace tim sudah di-build.

Alur hubungannya:

```
Teleop (ROS2) ─► MAVROS ─► ArduSub SITL ◄─► ArduPilotPlugin ─► Gazebo (robot vaquita di kolam)
```

Tentukan dulu lokasi workspace (sesuaikan dengan laptop kalian):

```bash
export WS=$HOME/WS-ROS2-MINI-ROV
```

1. **Terminal 1 Gazebo**
```bash
export GZ_SIM_SYSTEM_PLUGIN_PATH=$HOME/ardupilot_gazebo/build:${GZ_SIM_SYSTEM_PLUGIN_PATH}

cd $WS
source install/setup.bash
ros2 launch banyu_description sim.launch.py
```
Launch file ini memunculkan world, kolam, dan robot vaquita (xacro diubah ke URDF lalu di-spawn).

2. **Terminal 2 SITL**
```bash
cd ~/ardupilot/ArduSub
sim_vehicle.py -v ArduSub -f vectored --model JSON -L RATBeach
```
- `-f vectored`: frame 6 thruster, sama dengan susunan thruster di xacro.
- `--model JSON`: SITL tidak memakai fisika bawaannya, tapi menerima data dari Gazebo lewat plugin.
- `-L RATBeach`: lokasi awal (koordinat) simulasi.
- `--add-param-file`: memuat file parameter tim (frame, failsafe, dll) saat SITL mulai.

3. **Terminal 3 MAVROS**
```bash
ros2 launch mavros apm.launch fcu_url:=udp://127.0.0.1:14550@
```
Kalau kalian juga membuka QGC di laptop yang sama, ganti port MAVROS menjadi `14551` (`udp://127.0.0.1:14551@`) agar tidak bentrok, seperti di materi ArduSub.

4. **Terminal 4 Teleop Kalian**

Gunakan **MAVLink Bridge Node** dari materi ArduSub, atau perintah service/RC override dari terminal. Urutannya sama dengan di materi ArduSub: pilih mode, **arm**, lalu kirim perintah gerak, dan lihat robot bergerak di Gazebo.

```bash
ros2 service call /mavros/set_mode mavros_msgs/srv/SetMode "{base_mode: 0, custom_mode: 'MANUAL'}"
ros2 service call /mavros/cmd/arming mavros_msgs/srv/CommandBool "{value: true}"
```

**Memeriksa hasilnya:**

- Robot bergerak di Gazebo setelah arm dan RC override dikirim.
- `ros2 topic echo /mavros/state` menampilkan `connected: true` dan `armed: true`.
- Kamera dijembatani ke ROS2 lewat `ros_gz_bridge` (lihat bagian Bridge ke ROS2).

> **Urutan penting:** jalankan Gazebo lebih dulu, baru SITL. ArduPilotPlugin menunggu SITL tersambung lewat UDP, dan SITL membutuhkan Gazebo supaya data sensornya ada.

## Tugas

**Dasar (tanpa workspace tim)**

1. Jalankan `world.sdf` dan munculkan `box.sdf` di kedalaman 0.5 m. Jelaskan, dengan perhitungan volume dan massa, apakah kotak naik atau tenggelam dan kenapa.
2. Ubah massa `box.sdf` supaya kotak **melayang netral** (tidak naik, tidak turun) di dalam air, lalu buktikan di Gazebo.
3. Buat model baru `kapsul.sdf` berisi satu link berbentuk silinder dengan `<visual>`, `<collision>`, dan `<inertial>` yang benar. Munculkan di kolam dan buat apung positif ringan.
4. Jelaskan perbedaan SDF, URDF, dan XACRO dengan kata-kata kalian sendiri, dan sebutkan kapan memakai masing-masing.

**Lanjutan (dengan workspace tim)**

5. Ubah **massa `base_link`** pada `vaquita.xacro` (misalnya +2 kg) dan amati perilaku robot di air. Jelaskan kenapa robot tenggelam atau butuh thruster vertikal bekerja lebih keras.
6. Jembatani topic **kamera depan** ke ROS2 dengan `ros_gz_bridge`, lalu tunjukkan `ros2 topic hz` dan tampilan di `rqt_image_view`.
7. Jalankan **Praktek 2 lengkap** (Gazebo, SITL, MAVROS, teleop), arm robot, dan gerakkan maju selama 5 detik. Sertakan screenshot robot yang bergerak dan keluaran `/mavros/state`.
8. **Pertanyaan:**
   - Kenapa collision robot dibuat berupa kotak, bukan mesh yang sama dengan visual?
   - Apa yang terjadi kalau frame di Gazebo (susunan thruster) tidak cocok dengan frame yang dipilih di ArduSub?
   - Kenapa topic kamera di Gazebo tidak langsung muncul di ROS2?

## Refrensi:
- [Gazebo Harmonic](https://gazebosim.org/docs/harmonic/)
- [ArduPilot: Using SITL with Gazebo](https://www.ardupilot.org/dev/docs/sitl-with-gazebo.html)
- [ardupilot_gazebo (GitHub)](https://github.com/ArduPilot/ardupilot_gazebo)
