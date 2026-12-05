// generated from rosidl_generator_cpp/resource/idl__builder.hpp.em
// with input from interfaces:srv/Add.idl
// generated code does not contain a copyright notice

// IWYU pragma: private, include "interfaces/srv/add.hpp"


#ifndef INTERFACES__SRV__DETAIL__ADD__BUILDER_HPP_
#define INTERFACES__SRV__DETAIL__ADD__BUILDER_HPP_

#include <algorithm>
#include <utility>

#include "interfaces/srv/detail/add__struct.hpp"
#include "rosidl_runtime_cpp/message_initialization.hpp"


namespace interfaces
{

namespace srv
{

namespace builder
{

class Init_Add_Request_b
{
public:
  explicit Init_Add_Request_b(::interfaces::srv::Add_Request & msg)
  : msg_(msg)
  {}
  ::interfaces::srv::Add_Request b(::interfaces::srv::Add_Request::_b_type arg)
  {
    msg_.b = std::move(arg);
    return std::move(msg_);
  }

private:
  ::interfaces::srv::Add_Request msg_;
};

class Init_Add_Request_a
{
public:
  Init_Add_Request_a()
  : msg_(::rosidl_runtime_cpp::MessageInitialization::SKIP)
  {}
  Init_Add_Request_b a(::interfaces::srv::Add_Request::_a_type arg)
  {
    msg_.a = std::move(arg);
    return Init_Add_Request_b(msg_);
  }

private:
  ::interfaces::srv::Add_Request msg_;
};

}  // namespace builder

}  // namespace srv

template<typename MessageType>
auto build();

template<>
inline
auto build<::interfaces::srv::Add_Request>()
{
  return interfaces::srv::builder::Init_Add_Request_a();
}

}  // namespace interfaces


namespace interfaces
{

namespace srv
{

namespace builder
{

class Init_Add_Response_sum
{
public:
  Init_Add_Response_sum()
  : msg_(::rosidl_runtime_cpp::MessageInitialization::SKIP)
  {}
  ::interfaces::srv::Add_Response sum(::interfaces::srv::Add_Response::_sum_type arg)
  {
    msg_.sum = std::move(arg);
    return std::move(msg_);
  }

private:
  ::interfaces::srv::Add_Response msg_;
};

}  // namespace builder

}  // namespace srv

template<typename MessageType>
auto build();

template<>
inline
auto build<::interfaces::srv::Add_Response>()
{
  return interfaces::srv::builder::Init_Add_Response_sum();
}

}  // namespace interfaces


namespace interfaces
{

namespace srv
{

namespace builder
{

class Init_Add_Event_response
{
public:
  explicit Init_Add_Event_response(::interfaces::srv::Add_Event & msg)
  : msg_(msg)
  {}
  ::interfaces::srv::Add_Event response(::interfaces::srv::Add_Event::_response_type arg)
  {
    msg_.response = std::move(arg);
    return std::move(msg_);
  }

private:
  ::interfaces::srv::Add_Event msg_;
};

class Init_Add_Event_request
{
public:
  explicit Init_Add_Event_request(::interfaces::srv::Add_Event & msg)
  : msg_(msg)
  {}
  Init_Add_Event_response request(::interfaces::srv::Add_Event::_request_type arg)
  {
    msg_.request = std::move(arg);
    return Init_Add_Event_response(msg_);
  }

private:
  ::interfaces::srv::Add_Event msg_;
};

class Init_Add_Event_info
{
public:
  Init_Add_Event_info()
  : msg_(::rosidl_runtime_cpp::MessageInitialization::SKIP)
  {}
  Init_Add_Event_request info(::interfaces::srv::Add_Event::_info_type arg)
  {
    msg_.info = std::move(arg);
    return Init_Add_Event_request(msg_);
  }

private:
  ::interfaces::srv::Add_Event msg_;
};

}  // namespace builder

}  // namespace srv

template<typename MessageType>
auto build();

template<>
inline
auto build<::interfaces::srv::Add_Event>()
{
  return interfaces::srv::builder::Init_Add_Event_info();
}

}  // namespace interfaces

#endif  // INTERFACES__SRV__DETAIL__ADD__BUILDER_HPP_
