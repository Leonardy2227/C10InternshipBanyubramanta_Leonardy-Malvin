## IDENTITAS:
Nama: Leonardy Malvin <br>
NRP: 5024261039 <br>
Departemen: Teknik Komputer <br>

## HOW TO RUN:
1. Lakukan git clone terlebih dahulu untuk mengcopy folder pada repository

    ```bash
    git clone https://github.com/Leonardy2227/C10InternshipBanyubramanta_Leonardy-Malvin.git
    ```
2. Masuk ke dalam folder tersebut
    ```bash
    cd ~/C10InternshipBanyubramanta_Leonardy-Malvin
    ```
3. lakukan colcon build dan source setup bash
    ```bash
    colcon build --packages-select controller
    source install/setup.bash
    ```
4. Jalankan joy_node di terminal pertama
    ```bash
    ros2 run joy joy_node
    ```
5. Jalankan package controller di terminal kedua
    ```bash
    ros2 run controller controller
    ```
6. Jalankan ros topic echo untuk melihat perubahan pada linear dan angular
    ```bash
    ros2 topic echo /cmd_vel
    ```

