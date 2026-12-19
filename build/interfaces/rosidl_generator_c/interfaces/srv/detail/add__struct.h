// generated from rosidl_generator_c/resource/idl__struct.h.em
// with input from interfaces:srv/Add.idl
// generated code does not contain a copyright notice

// IWYU pragma: private, include "interfaces/srv/add.h"


#ifndef INTERFACES__SRV__DETAIL__ADD__STRUCT_H_
#define INTERFACES__SRV__DETAIL__ADD__STRUCT_H_

#ifdef __cplusplus
extern "C"
{
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>


// Constants defined in the message

/// Struct defined in srv/Add in the package interfaces.
typedef struct interfaces__srv__Add_Request
{
  int16_t a;
  int16_t b;
} interfaces__srv__Add_Request;

// Struct for a sequence of interfaces__srv__Add_Request.
typedef struct interfaces__srv__Add_Request__Sequence
{
  interfaces__srv__Add_Request * data;
  /// The number of valid items in data
  size_t size;
  /// The number of allocated items in data
  size_t capacity;
} interfaces__srv__Add_Request__Sequence;

// Constants defined in the message

/// Struct defined in srv/Add in the package interfaces.
typedef struct interfaces__srv__Add_Response
{
  int16_t sum;
} interfaces__srv__Add_Response;

// Struct for a sequence of interfaces__srv__Add_Response.
typedef struct interfaces__srv__Add_Response__Sequence
{
  interfaces__srv__Add_Response * data;
  /// The number of valid items in data
  size_t size;
  /// The number of allocated items in data
  size_t capacity;
} interfaces__srv__Add_Response__Sequence;

// Constants defined in the message

// Include directives for member types
// Member 'info'
#include "service_msgs/msg/detail/service_event_info__struct.h"

// constants for array fields with an upper bound
// request
enum
{
  interfaces__srv__Add_Event__request__MAX_SIZE = 1
};
// response
enum
{
  interfaces__srv__Add_Event__response__MAX_SIZE = 1
};

/// Struct defined in srv/Add in the package interfaces.
typedef struct interfaces__srv__Add_Event
{
  service_msgs__msg__ServiceEventInfo info;
  interfaces__srv__Add_Request__Sequence request;
  interfaces__srv__Add_Response__Sequence response;
} interfaces__srv__Add_Event;

// Struct for a sequence of interfaces__srv__Add_Event.
typedef struct interfaces__srv__Add_Event__Sequence
{
  interfaces__srv__Add_Event * data;
  /// The number of valid items in data
  size_t size;
  /// The number of allocated items in data
  size_t capacity;
} interfaces__srv__Add_Event__Sequence;

#ifdef __cplusplus
}
#endif

#endif  // INTERFACES__SRV__DETAIL__ADD__STRUCT_H_
