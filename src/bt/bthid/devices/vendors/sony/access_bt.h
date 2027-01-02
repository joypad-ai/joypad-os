// access_bt.h - PlayStation Access controller over Bluetooth
#ifndef ACCESS_BT_H
#define ACCESS_BT_H

#include "bt/bthid/bthid.h"

extern const bthid_driver_t access_bt_driver;

void access_bt_register(void);

#endif // ACCESS_BT_H
