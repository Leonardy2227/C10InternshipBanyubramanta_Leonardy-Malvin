# banyu_bt — BehaviorTree.CPP v4 mission runner

Paket ini menjalankan misi otomatis ROV **Banyu/Vaquita** (ArduSub SITL +
MAVROS + Gazebo) memakai BehaviorTree.CPP **v4** (ROS 2 Jazzy).

> **Catatan penting:** file acuan `misi_auto.xml` tidak ditemukan di workspace
> maupun di sistem. `trees/misi_auto.xml` di paket ini adalah **rekonstruksi**
> yang mengikuti struktur yang diminta: sub-tree `Persiapan`, `CariQR`,
> `TurunScan`, `Docking`, `Pasang`, `NaikCariA`, dengan root
> `Fallback[MisiUtama, SafeStop]`. Semua asumsi ditandai di bagian bawah.

## Isi paket

```
banyu_bt/
├── include/banyu_bt/        # header node + MissionContext
├── src/
│   ├── bt_runner.cpp        # node ROS 2, tick 20 Hz, mode AUTO/MANUAL, Groot2
│   ├── mission_context.cpp  # publisher/subscriber + snapshot sensor
│   ├── motion_nodes.cpp     # Move, RotateYaw, TrackQR, ForwardOnLine, Stop
│   ├── vision_nodes.cpp     # QRVisible, QRDecoded, QRCloseEnough, QRAligned,
│   │                        # QRGone, LetterVisible
│   ├── servo_nodes.cpp      # ServoSet, SuctionAttach, SafeStop
│   └── depth_nodes.cpp      # AtDepthLimit, AscendBy
├── trees/misi_auto.xml      # tree + TreeNodesModel (port untuk Groot2)
├── config/bt_params.yaml    # semua angka/topic/threshold sebagai parameter
├── launch/bt_mission.launch.py
└── README.md
```

## Alur misi (rekonstruksi)

1. **Persiapan** — servo suction turun (`servo_down`), putar 180°, settle.
2. **CariQR** — mundur pelan sampai QR terlihat YOLO.
3. **TurunScan** — turun pelan sambil menjaga QR di tengah sampai QR ter-decode.
4. **Docking** — align QR, lalu maju pelan sampai QR "cukup dekat" atau hilang
   (tertutup badan ROV). `ForwardOnLine` sengaja **tidak gagal** saat QR
   hilang; `QRGone` yang mengakhiri tahap.
5. **Pasang** — turun sampai dasar (`AtDepthLimit bottom`), nyedot
   (`/model/vaquita/suction_attach`; servo tetap di posisi turun), lalu naik
   sedikit (`AscendBy`).
6. **NaikCariA** — naik ke permukaan (`AtDepthLimit top`), lalu putar mencari
   huruf target (`LetterVisible`, default `A`).

Tiap tahap dibungkus `<Timeout>`; timeout → `FAILURE` → root menjalankan
`SafeStop` (gerak nol, servo aman, `FAILURE`).

## Node BT

| Node | Tipe | Fungsi |
|---|---|---|
| `Move` | StatefulAction | Perintah `surge/sway/heave/yaw` selama `duration_s` (0 = sampai di-halt) |
| `RotateYaw` | StatefulAction | Putar relatif `delta_deg` memakai yaw IMU, wrap ±π, toleransi derajat |
| `TrackQR` | StatefulAction | Sway+yaw dari error center QR, heave feed-forward; gagal setelah `lost_frames` |
| `ForwardOnLine` | StatefulAction | Surge konstan sambil menjaga QR di tengah; tidak gagal saat QR hilang |
| `Stop` | StatefulAction | Tahan gerak nol selama `hold_s` lalu SUCCESS |
| `ServoSet` | StatefulAction | Kirim sudut servo (radian), tunggu `wait_s` (tanpa feedback) |
| `SuctionAttach` | StatefulAction | Kirim attach ke `sim_suction_manager`, tunggu `wait_s` |
| `AscendBy` | StatefulAction | Naik/turun tertutup `delta_m` dari depth saat start; `min_cmd` menjaga heave tetap di atas deadzone RC |
| `SafeStop` | StatefulAction | Nol + servo aman + `FAILURE` |
| `QRVisible` | Condition | Debounce `min_frames` + `hold_frames` |
| `QRDecoded` | Condition | True setelah `/qr/result` non-kosong |
| `QRCloseEnough` | Condition | Box menyentuh `margin_px` tepi frame atau lebar ≥ `close_ratio` |
| `QRAligned` | Condition | \|error_x\| ≤ `align_ratio` dengan debounce |
| `QRGone` | Condition | `frames` frame berturut-turut tanpa QR |
| `LetterVisible` | Condition | Debounce untuk `/letter/detection` |
| `AtDepthLimit` | Condition | Bandingkan depth dengan `depth_bottom`/`depth_top` |

Semua action gerak menerbitkan `/bt/cmd_vel` (`geometry_msgs/Twist`,
`linear.x` surge, `linear.y` sway, `linear.z` heave, `angular.z` yaw,
ternormalisasi −1..1) dan **selalu menerbitkan nol di `onHalted()`**.

`TrackQR` memakai **sway + yaw** dari error horizontal (`kp_sway`, `kp_yaw`):
sway menjaga QR di tengah tanpa memutar heading, sedangkan yaw (gain lebih
kecil) membantu menyelaraskan kamera bawah. Error vertikal (`y`) tidak dipakai
secara default; heave hanya feed-forward dari port `heave`. Kedua gain bisa
diset 0 lewat parameter bila salah satu tidak diinginkan.

## Topik

| Topik | Tipe | Arah |
|---|---|---|
| `/mode` | `std_msgs/String` | masuk; `AUTO`/`AUTONOMOUS` vs `MANUAL` (latched) |
| `/bt/cmd_vel` | `geometry_msgs/Twist` | keluar ke `joy_to_mavros` |
| `/bt/status` | `std_msgs/String` | keluar, latched: `IDLE`, `WAITING`, `RUNNING:<tahap>`, `SUCCESS`, `FAILURE` |
| `/qr/detection` | `std_msgs/Float32MultiArray` | masuk dari `qr_detector` |
| `/letter/detection` | `std_msgs/Float32MultiArray` | masuk dari `letter_detector` |
| `/qr/result` | `std_msgs/String` | masuk |
| `/mavros/imu/data` | `sensor_msgs/Imu` | yaw |
| `/mavros/global_position/rel_alt` | `std_msgs/Float64` | depth (negatif = dalam) |
| `/model/vaquita/servo_cmd` | `std_msgs/Float64` | servo Gazebo (radian) |
| `/model/vaquita/suction_attach` | `std_msgs/Empty` | attach payload |

Format `Float32MultiArray` deteksi:
`[visible(0/1), cx, cy, w, h, img_w, img_h, conf]`, dikirim **setiap frame**
termasuk saat tidak ada deteksi (`visible=0`).

## Perubahan pada paket lain

- `banyu_vision/qr_detection.py`: tambah publisher `/qr/detection` (setiap
  frame). Topic lain dan perilaku lama dipertahankan; tetap bisa dijalankan
  langsung dengan `python3 banyu_vision/qr_detection.py`.
- `banyu_vision/letter_detection.py` (**baru**): detektor huruf generik
  (`model_path`, `image_topic`, `topic_prefix`, `class_name`), publish
  `/letter/detection`, `/letter/debug_image`, `/letter/result`. Pencocokan
  `class_name` tidak harus sama persis: target `A` cocok dengan kelas model
  `huruf A` (case-insensitive, kata terakhir).
- `banyu_vision/setup.py`: entry point `letter_detection`.
- `banyu_description/scripts/joy_to_mavros.py`: `_auto_channels()` sekarang
  membaca `/bt/cmd_vel` **hanya saat AUTO** dan memetakan ke 6 kanal RC.
  Node ini tetap satu-satunya penulis `/mavros/rc/override`; MANUAL tidak
  berubah. Timeout `bt_cmd_vel_timeout` membuat kanal netral bila BT berhenti
  mengirim. Tanda kanal AUTO memakai `bt_invert_*` yang terpisah dari
  `invert_*` joystick, jadi kalibrasi AUTO tidak mengubah MANUAL.
  Masuk AUTO bisa dari **LT (axis 2)** maupun **RT (axis 5)**.
  Sebelum reset pose, node juga mengirim `suction_detach` (parameter
  `detach_on_auto_reset`, default `true`) supaya payload dari run yang
  dihentikan tidak ikut ter-teleport dan menutupi kamera bawah.
- `banyu_description/launch/teleop.launch.py`: ikut menjalankan `bt_runner`
  (`start_bt`) dan kedua detektor (`start_vision`) supaya menekan LT langsung
  menjalankan misi. Bisa dimatikan per argumen.

## Build

```bash
cd ~/WS-ROS2-MINI-ROV
source /opt/ros/jazzy/setup.bash
colcon build --packages-select banyu_bt banyu_vision banyu_description
source install/setup.bash
```

`banyu_description` ikut di-build karena `joy_to_mavros.py` berubah.

## Menjalankan

Cara yang dimaksud "langsung dari teleop": satu launch teleop sekarang ikut
menjalankan `bt_runner` + kedua detektor. Jadi cukup tekan LT, selesai.

```bash
# Terminal 1: simulator + MAVROS (contoh yang dipakai sekarang)
ros2 launch banyu_description sim.launch.py

# Terminal 2: stik + BT + vision, semuanya sekaligus
ros2 launch banyu_description teleop.launch.py
```

Setelah ROV armed (urutan reset selesai), tekan **LT** sekali. Terminal
`bt_runner` akan menampilkan `>>> BT START` lalu `>>> TAHAP: Persiapan`.
Tekan **A** untuk keluar ke MANUAL; tree langsung di-halt dan gerak nol.

Opsi yang sering dipakai:

```bash
# Hanya manual, tanpa BT/vision
ros2 launch banyu_description teleop.launch.py start_bt:=false start_vision:=false

# Detektor sudah jalan di terminal lain
ros2 launch banyu_description teleop.launch.py start_vision:=false

# Uji satu sub-tree saja
ros2 launch banyu_description teleop.launch.py tree_id:=CariQR
```

Alternatif tanpa teleop (misalnya untuk Groot2/debug saja):

```bash
ros2 launch banyu_bt bt_mission.launch.py
ros2 launch banyu_bt bt_mission.launch.py start_vision:=false
ros2 launch banyu_bt bt_mission.launch.py tree_file:=/path/ke/tree.xml
```

> Jangan menjalankan `teleop.launch.py` (dengan `start_bt:=true`) **dan**
> `bt_mission.launch.py` bersamaan: keduanya memakai nama node `bt_runner`,
> port Groot2 `1667`, dan topik deteksi yang sama.

`bt_runner` hanya tick saat `/mode` = `AUTO`/`AUTONOMOUS` **dan**
`/mavros/state.armed == true`. Gate armed ini penting: `joy_to_mavros`
men-disarm, reset pose Gazebo, menunggu `settle_time`, baru meng-arm. Tanpa
gate, BT bisa mengirim gerak saat kendaraan masih disarmed.

## Teleop Xbox 360

Pemetaan default (bisa diubah lewat parameter launch/ROS):

| Input | Fungsi |
|---|---|
| Left stick X / Y | sway / surge (MANUAL) |
| Right stick X / Y | yaw / heave (MANUAL) |
| **LT (axis 2)** | masuk AUTO sekali tekan (edge) |
| **RT (axis 5)** | alternatif masuk AUTO |
| **A (btn 0)** | **MANUAL**: keluar AUTO → MANUAL; di MANUAL = set mode MANUAL |
| **B (btn 1)** | STABILIZE (hanya di MANUAL; di AUTO tidak berlaku) |
| **X (btn 2)** | ALT_HOLD (hanya di MANUAL; di AUTO tidak berlaku) |
| Start / Back (btn 7/6) | arm / disarm (MANUAL saja) |
| LB / RB / Y (btn 4/5/3) | servo suction turun / naik / center |
| D-pad kanan (axis 6) | toggle slow mode |
| D-pad atas/bawah (axis 7) | attach / detach suction |

LT dan RT sama-sama didukung karena joy_node Xbox 360 melaporkan keduanya
sebagai axis 2 dan 5 (+1 lepas, −1 ditekan). Ubah lewat
`axis_lt`/`axis_rt`/`rt_threshold` bila urutan axis di mesin lain berbeda.

## Groot2

`bt_runner` membuka `BT::Groot2Publisher` di port `1667` (parameter
`groot2_port`). Hubungkan Groot2 ke `localhost:1667`, lalu load
`install/banyu_bt/share/banyu_bt/trees/misi_auto.xml` untuk melihat port node.

## Urutan pengujian yang disarankan

1. **Load XML**: jalankan `teleop.launch.py` (atau `bt_runner` saja), pastikan
   tidak ada error parsing / port yang tidak dikenal dan Groot2 bisa connect.
2. **AUTO start**: tekan LT. Terminal harus memuat `>>> MODE AUTO diterima`,
   lalu setelah armed `>>> BT START`, status `WAITING` → `RUNNING:Persiapan`.
   Tidak ada tick sebelum AUTO + armed.
3. **MANUAL halt**: tekan A saat misi berjalan. Tree harus halt, `/bt/cmd_vel`
   nol, servo ke `servo_safe`, status `IDLE`.
4. **Per sub-tree**: `tree_id:=Persiapan`, lalu `CariQR`, `TurunScan`,
   `Docking`, `Pasang`, `NaikCariA`. Cek `ros2 topic echo /bt/cmd_vel` dan
   `/bt/status`.
5. **Vision**: `ros2 topic echo /qr/detection` dan `/letter/detection` harus
   mengalir walau tidak ada objek. Cek `/qr/debug_image` di
   `rqt_image_view`.
6. **Misi penuh**: nyalakan semua; sukses → `>>> MISI SELESAI (SUCCESS)`,
   gagal/timeout → `>>> MISI GAGAL (SafeStop)`.
7. **Sign check**: kalau koreksi sway/yaw menjauh dari QR, balik
   `qr_sway_sign` / `qr_yaw_sign`. Kalau arah gerak RC saat AUTO terbalik,
   sesuaikan `bt_invert_surge` / `bt_invert_sway` / `bt_invert_heave` /
   `bt_invert_yaw` (parameter ini terpisah, tidak mengubah MANUAL).

## Asumsi / hal yang perlu diverifikasi di simulator

- **XML acuan tidak ada** — struktur dan urutan tahap di atas adalah
  rekonstruksi dari deskripsi algoritma, bukan salinan file asli.
- **Servo**: memakai `/model/vaquita/servo_cmd` (Gazebo
  `JointPositionController`, radian), sesuai keputusan. Backend MAVROS
  `MAV_CMD_DO_SET_SERVO` tidak diimplementasikan; parameter `servo_backend`
  hanya memberi peringatan bila bukan `gazebo`.
- **Depth**: `/mavros/global_position/rel_alt`, negatif = lebih dalam.
  `depth_bottom=-0.85` dan `depth_top=-0.10` adalah nilai awal; sesuaikan
  dengan geometri kolam.
- **Yaw**: dari `/mavros/imu/data`. `/mavros/global_position/compass_hdg`
  tidak dipakai karena bukan yaw ENU.
- **Attach**: `/model/vaquita/suction_attach` diteruskan oleh
  `sim_suction_manager.py` ke plugin Gazebo setelah cek jarak.
- **Gate armed**: `bt_runner` menunggu `/mavros/state.armed == true` sebelum
  tick pertama (`require_armed: true`). Di SITL `joy_to_mavros` meng-arm
  setelah reset pose; kalau ingin mengetes BT tanpa arm, set
  `require_armed:=false`.
- **`QRCloseEnough` vs `QRGone` di Docking**: dipilih "berhenti saat cukup
  dekat ATAU QR hilang", karena QR bisa tertutup saat payload menyentuh
  target. Sesuaikan `qr_close_*`/`qr_gone_frames` bila perilaku asli berbeda.
- **Kecepatan, gain, timeout, margin, dan nama topic** semuanya parameter di
  `config/bt_params.yaml`; tidak ada angka gerak yang di-hardcode di node.
