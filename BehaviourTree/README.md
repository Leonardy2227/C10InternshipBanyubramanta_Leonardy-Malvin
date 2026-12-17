## IDENTITY:
Nama: Leonardy Malvin <br>
NRP: 5024261039 <br>
Departemen: Teknik Komputer <br>

## HOW TO RUN:
1. Lakukan git clone terlebih dahulu untuk mengcopy folder pada repository
    ```bash
    git clone https://github.com/Leonardy2227/C10InternshipBanyubramanta_Leonardy-Malvin.git
    ```
2. Masuk ke dalam folder tersebut dan masuk ke behavior tree
    ```bash
    cd ~/C10InternshipBanyubramanta_Leonardy-Malvin/BehaviourTree/
    ```
3. lakukan colcon build dan source setup bash
    ```bash
    colcon build
    source install/setup.bash
    ```
4. Jalankan behavior tree di terminal pertama
    ```bash
    ros2 run turtlesim_bt_tutorial auv_mission_bt
    ```
5. Jalankan turtlesim di terminal kedua
    ```bash
    ros2 run turtlesim turtlesim_node
    ```
6. Jalankan testing misi di terminal 3
    ```bash
    # 1. Uji Geofence Recovery (teleport ke dekat dinding)
    ros2 service call /turtle1/teleport_absolute turtlesim/srv/TeleportAbsolute "{x: 10.2, y: 5.5, theta: 0.0}"

    # 2. Uji Low Battery -> Return-to-Home (pena biru, menuju 5.5, 5.5)
    ros2 topic pub --once /battery_level std_msgs/msg/Float32 "{data: 15.0}"

    # 3. Uji Emergency Stop saat sedang bergerak/berputar (berhenti instan, pena kuning)
    ros2 topic pub --once /emergency_stop std_msgs/msg/Bool "{data: true}"

    # 4. Uji Resume setelah Emergency Stop dilepas & baterai terisi kembali
    ros2 topic pub --once /emergency_stop std_msgs/msg/Bool "{data: false}"
    ros2 topic pub --once /battery_level std_msgs/msg/Float32 "{data: 80.0}"
    ```
## CODE EXPLAINE
### BehaviorTree
- Emergency Stop
```bash
 <ReactiveSequence name="EmergencyStop">
    <IsEmergencyStop/>
    <DriveForward speed="0.0"/>
    <SetPenColor r="255" g="255" b="0" width="3"/>
 </ReactiveSequence>
```

Kode ini ditaruh dibagian paling atas pada reactivefallback karena emergency stop harus berada pada urutan prioritas yang pertama. Pada sistem reactivefallback, untuk setiap ticknya, kode tetap akan dicek ulang meski kode tersebut sudah pernah success. Kemudian, reactivesequence disini juga memiliki fungsi yang mirip, dimana dengan reactivesequence ini akan mengecek ulang untuk tiap ticknya meskipun kode tersebut sudah pernah berjalan dan succes. Lalu, IsEmergencyStop berfungsi untuk mengecek apakah emergencystop bernilai true atau false, kemudian saat emergencystop bernilai true maka speed dari turtle akan di set menjadi 0.0 kemudian pen color atau jalur yang dibentuk turtle akan diset menjadi warna kuning.

- Low Battery & Return-to-Home
```bash
<ReactiveSequence name="LowBatteryRTH">
    <IsBatteryLow max_level="20.0"/>
    <ReactiveFallback name="GoHomeOrIdle">

    <ReactiveSequence name="GoHome">
        <Returntohome home_x="5.5" home_y="5.5" tol="0.5" home_theta="{home_theta}"/>
        <Sequence name="TurnThenDrive">
        <SetPenColor r="0" g="120" b="255" width="3"/>
        <ForceSuccess>
            <Timeout msec="3000">
            <RotateTurtle theta="{home_theta}"/>
            </Timeout>
        </ForceSuccess>
        <DriveForward speed="2.0"/>
        <Sleep msec="100"/>
        </Sequence>
    </ReactiveSequence>

    <Sequence name="HomeIdle">
        <DriveForward speed="0.0"/>
        <SetPenColor r="0" g="120" b="255" width="3"/>
    </Sequence>

    </ReactiveFallback>
</ReactiveSequence>
```

Kode ini merupakan prioritas yang kedua dan akan dijalankan saat emergencystop bernilai false. Saat nilai baterai mencapai kurang dari sama dengan 20, maka reactivesequence lowbatteryrth akan aktif, lalu masuk ke reactivefallback gohomeidl, yang dimana dalamnya ada reactivesequence gohome agar prosesnya terpantau dan dicek ulang di setiap tick. Setelah itu, returntohome akan mengecek posisi turtle terhadap titik home x = 5.5 dan y = 5.5 dengan toleransi sebesar 0.5. Selama turtle belum berjarak 0.5 dari posisi tersebut, returntohome akan bernilai success dan mengisi home_theta. Lalu, pen color turtle diubah menjadi warna biru, heading turtle disesuaikan dengan home_theta dan turtle diberikan waktu maksimal 3 detik untuk berotasi. Karena memakai forcesuccess, setelah rotasi selesai atau timeout 3 detik, turtle tetap lanjut berjalan ke arah tersebut dengan kecepatan 2.0 lalu diberi jeda 0,1 detik. Kemudian, saat turtle sudah berjarak 0.5 dari posisi home, returntohome akan bernilai failure sehingga gohome ikut gagal, lalu reactivefallback pindah ke bagian homeidle, dimana speed turtle akan di set menjadi 0.0 dan pen color tetap biru agar turtle berhenti di posisi home.

- Geofence Recovery & Patrol
```bash
<Fallback name="PatrolOrRecover">
    <!-- Branch 1: Cruise safely while path inside geofence is clear -->
    <ReactiveSequence name="SafePatrol">
    <CheckInsideBounds margin="2.0" escape_theta="{escape_theta}"/>
    <Sequence name="CruiseStep">
        <SetPenColor r="0" g="255" b="0" width="3"/>
        <DriveForward speed="5.0"/>
        <Sleep msec="200"/>
    </Sequence>
    </ReactiveSequence>

    <!-- Branch 2: Stop cleanly and turn 90 deg (or inward) at boundary -->
    <Sequence name="BoundaryRecovery">
    <DriveForward speed="0.0"/>
    <SetPenColor r="255" g="0" b="0" width="4"/>
    <Sleep msec="100"/>
    <ForceSuccess>
        <Timeout msec="3000">
        <RotateTurtle theta="{escape_theta}"/>
        </Timeout>
    </ForceSuccess>
    </Sequence>
</Fallback>
```
Kode ini merupakan prioritas yang ketiga, dimana pada misi atau fitur ini menggunakan fitur fallback, artinya, kode akan melakukan pengecekan terlebih dahulu pada kondisi atau branch yang A, apabila A mengirimkan output berupa false, maka akan dilanjutkan pada pengecekan yang kedua. Berbeda dengan reactivefallback, pada setiap ticknya fallback tidak akan melakukan pengecekan ulang, dan akan melanjutkan proses yang sedang running, dan membiarkan kondisi atau kode yang sebelumnya. Kemudiann, digunakan reactivesequence pada branch 1 agar tetap dilakukan pengecekan ulang apakah turtle berada pada jalur yang aman atau tidak keluar dari batas margin. Apabila turtle berada pada jalur yang aman, maka turtle akan bergerak dengan kecepatan 5.0 selama 0,2 detik dengan color pen berwarna hijau. Lalu pada branch yang kedua ini, berfungsi apabila turtle sudah mencapai ujung margin atau sudah mentok (jalur tidak aman), nantnya turtle akan berotasi 90 derajat berlawanan arah jarum jam. Saat berotasi kecepatan turtle di set menjadi 0.0 dan diberikan jeda 0,1 detik lalu turtle akan berotasi atau berputar maksimal 3 detik. 

