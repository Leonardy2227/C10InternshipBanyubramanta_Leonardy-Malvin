## IDENTITAS:
Nama: Leonardy Malvin <br>
NRP: 5024261039 <br>
Departemen: Teknik Komputer <br>

## HOW TO RUN:
Sambungkan terlebih dahulu stik xbox360 ke laptop/pc lalu lakukan:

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
    Tampilan terminal saat dicoba dan berhasil:
   <img width="1528" height="614" alt="Screenshot from 2026-12-05 15-06-22" src="https://github.com/user-attachments/assets/9468846e-32ff-42b0-bc07-2efd5db3d7ea" />

## SOURCE BASE CODE:
Disini saya menggunakan kode yang sudah diberikan di github sebagai base code atau skeleton code berupa:
- pub.cpp
```cpp
#include <chrono>
#include <functional>
#include <memory>
#include <string>

#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/string.hpp"

using namespace std::chrono_literals;

class MinimalPublisher : public rclcpp::Node
{
public:
  MinimalPublisher()
  : Node("minimal_publisher"), count_(0)
  {
    publisher_ = this->create_publisher<std_msgs::msg::String>("topic", 10);
    timer_ = this->create_wall_timer(
      500ms, std::bind(&MinimalPublisher::timer_callback, this));
  }

private:
  void timer_callback()
  {
    auto message = std_msgs::msg::String();
    message.data = "Hello, world! " + std::to_string(count_++);
    RCLCPP_INFO(this->get_logger(), "Publishing: '%s'", message.data.c_str());
    publisher_->publish(message);
  }

  rclcpp::TimerBase::SharedPtr timer_;
  rclcpp::Publisher<std_msgs::msg::String>::SharedPtr publisher_;
  size_t count_;
};

int main(int argc, char * argv[])
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<MinimalPublisher>());
  rclcpp::shutdown();
  return 0;
}
```
dan sub.cpp
```cpp
#include <memory>

#include "rclcpp/rclcpp.hpp"
#include "std_msgs/msg/string.hpp"

using std::placeholders::_1;

class MinimalSubscriber : public rclcpp::Node
{
public:
  MinimalSubscriber()
  : Node("minimal_subscriber")
  {
    subscription_ = this->create_subscription<std_msgs::msg::String>(
      "topic", 10, std::bind(&MinimalSubscriber::topic_callback, this, _1));
  }

private:
  void topic_callback(const std_msgs::msg::String & msg) const
  {
    RCLCPP_INFO(this->get_logger(), "I heard: '%s'", msg.data.c_str());
  }

  rclcpp::Subscription<std_msgs::msg::String>::SharedPtr subscription_;
};

int main(int argc, char * argv[])
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<MinimalSubscriber>());
  rclcpp::shutdown();
  return 0;
}
```

## ALGORITHM EXPLANATION
Disini saya menggunakan algoritma berupa publisher dan subcriber yang sama seperti seblumnya. Pada kode yang saya buat, terdapat 2 buah node yaitu node joy (bawaan dari ros) dan node controller. Saat stik xbox di tehan atau ditekan, input tersebut akan diterima oleh node joy yang kemudian akan di publish sebagai sebuah topic bernama "joy". Lalu, topic tersebut akan di subscribe oleh node controller dan di proses disana. Kemudian, output dari node controller ini akan di publish kembali sebagai sebuah topic bernama "cmd_vel". Berikut pula beberapa penjelasan kode tambahan yang digunakan

<br>

Karena stik yang saya gunakan merupakan stik xbox360, maka kode yang saya buat juga dikhususkan hanya untuk stik xbox360. Berikut adalah tombol mana saja yang saya gunakan:

| Tombol dan Axes |          Control            |
|-----------------|-----------------------------|
| Joystick Kiri   | Kiri, kanan, maju, mundur   |
| Joystick Kanan  | Atas, bawah (depth)         |
| D-pad           | Pitch atas, pitch bawah     |
| LB, RB          | Yaw kiri, yaw kanan         |
| LT, RT          | Roll kiri, roll kanan       |

Oleh karena itu, kode yang saya gunakan berupa:
```cpp
double lt = (1.0 - msg.axes[2]) / 2.0;
double rt = (1.0 - msg.axes[5]) / 2.0;

cmd.linear.x  = dz(msg.axes[1]) * max_lin_;
cmd.linear.y  = dz(msg.axes[0]) * max_lin_;
cmd.linear.z  = dz(msg.axes[4]) * max_lin_;

cmd.angular.z = (msg.buttons[4] - msg.buttons[5]) * max_ang_;
cmd.angular.x = dz(rt - lt) * max_ang_;

if (msg.axes.size() > 7) cmd.angular.y = msg.axes[7] * max_ang_;
```

Kemudian, untuk menambah keterengan saat robot digerakan, saya menggunakan algoritma if pada hasil linear dan angular yang di publish ke cmd_vel. Saat linear x < 0 maka robot akan bergerak mundur dan sebaliknya saat x > 0 maka robot akan bergerak maju. Keterangan ini akan muncul sebagai hasil return untuk "RCLCPP_INFO(this->get_logger()" dan muncul pada terminal controller. Hal ini juga berlaku untuk y, dan z, dimana linear y mengatur posisi kiri kanan, linear z mengatur atas bawah, dan angular x mengatur roll, y mengatur pitch, serta z mengatur yaw. Kemudian saat robot sedang dalam posisi tidak bergerak (xyz pada linear dan angular tidak berubah), maka robot akan mengambalikan keterengan berupa diam Sehingga code yang saya gunakan yaitu:
```cpp
if (c.linear.x > 0)  add("bergerak maju");
if (c.linear.x < 0)  add("bergerak mundur");
if (c.linear.y > 0)  add("bergerak ke kiri");
if (c.linear.y < 0)  add("bergerak ke kanan");
if (c.linear.z > 0)  add("bergerak ke atas");
if (c.linear.z < 0)  add("bergerak ke bawah");
if (c.angular.z > 0) add("berputar ke kiri (yaw)");
if (c.angular.z < 0) add("berputar ke kanan (yaw)");
if (c.angular.x > 0) add("roll ke kanan");
if (c.angular.x < 0) add("roll ke kiri");
if (c.angular.y > 0) add("pitch menukik");
if (c.angular.y < 0) add("pitch mendongak");

return s.empty() ? "Diam" : s;
```

Dan saat terjadi 2 gerakan bersamaan, maka keterangan akan bertambah otomatis. Jadi, pada awalnya keterengan merupakan variabel dari s, artinya keterangan akan masuk ke varibel s sehingga apabila saat di tekan pertama dan dilanjut menekan tombol kedua tanpa melepas tombol pertama, variabel s masih terisi sehingga kode akan menambah kan "+" lalu menambahkan keterangan baru. Berikut adalah codenya:
```cpp
auto add = [&s](const std::string & t) {
    if (!s.empty()) s += " + ";
    s += t;
};
```

## DOCUMENTATION
Video testing:
https://drive.google.com/file/d/1rLXejeIIN9AR5lZkEO_ciEOqakadAHcE/view?usp=drivesdk
