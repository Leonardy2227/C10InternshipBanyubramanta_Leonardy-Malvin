## IDENTITAS:
Nama: Leonardy Malvin <br>
NRP: 5024261039 <br>
Departemen: Teknik Komputer <br>

## PENJELASAN:
- Package Vision: Berfungsi untuk menerima data dari kamera yang kemudian data tersebut akan dikirim dalam bentuk topic ke vision node dan diteruskan ke QR scan node dan object detection node.
- Package Teleop: Berfungsi untuk menerima data dari joystick yang kemudian data tersebut akan ditranslate oleh MAVLink Bridge.
- Package Navigation: Berfungsi untuk terus memantau kedalaman dari robot melalui depth sensor yang kemudian datanya akan di teruskan melalui topic menuju ke depth node.
- Package Base: Berisi MAVROS node yang akan meneruskan perintah dari MAVLink bridge ke pixhawk yang kemudian akan mengirim signal pwm ke esc dan esc akan menggerakkan thruster. Selain itu di package ini juga terdapat telemetry node yang berfungsi untuk membaca kondisi robot seperti state, IMU, dan baterai.

Jika kamera mati, maka vision node tidak menerima data dari kamera sehingga sensor_msgs/Image juga tidak akan dikirim ke vision node. Hal ini akan menyebabkan QR Scan node dan object detection node tidak akan bekerja karena tidak mendapatkan input atau data apapun. Lalu, jalur lain yang tidak bergantung pada kamera, tetap bisa berjalan. Joystick tetap bisa mengirim perintah lewat joy node, MAVLink Bridge, MAVROS, pixhawk, dan ESC sampai thruster bergerak, sensor depth juga masih bisa bekerja dan mengirimkan pesan ke depth node serta telemetry node juga tetap akan mengirim ROVState (state, IMU, baterai). Oleh karena itu, robot masih bisa dikendalikan secara manual tetapi tidak bisa menggunakan kamera sebagai deteksi visual.