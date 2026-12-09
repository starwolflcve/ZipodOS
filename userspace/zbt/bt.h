/*
 * ABI Bluetooth du noyau Linux, reprise de include/net/bluetooth/ (ces
 * en-têtes ne sont pas exportés vers l'espace utilisateur ; BlueZ en garde
 * aussi sa copie). Seul ce dont zbt se sert.
 */
#ifndef ZBT_BT_H
#define ZBT_BT_H

#include <stdint.h>
#include <sys/ioctl.h>
#include <sys/socket.h>

#ifndef AF_BLUETOOTH
#define AF_BLUETOOTH 31
#endif
#define SOL_BLUETOOTH  274
#define SOL_L2CAP      6
#define BTPROTO_L2CAP  0
#define BTPROTO_HCI    1
#define BTPROTO_HIDP   6

#define BT_SECURITY    4
struct bt_security {
    uint8_t level;
    uint8_t key_size;
};
#define BT_SNDMTU      12
#define BT_RCVMTU      13

#define L2CAP_OPTIONS  0x01
struct l2cap_options {
    uint16_t omtu;
    uint16_t imtu;
    uint16_t flush_to;
    uint8_t mode;
    uint8_t fcs;
    uint8_t max_tx;
    uint16_t txwin_size;
};

struct sockaddr_l2 {
    sa_family_t l2_family;
    uint16_t l2_psm;              /* petit-boutiste */
    uint8_t l2_bdaddr[6];
    uint16_t l2_cid;
    uint8_t l2_bdaddr_type;
};
#define BDADDR_BREDR   0x00

struct sockaddr_hci {
    sa_family_t hci_family;
    unsigned short hci_dev;
    unsigned short hci_channel;
};
#define HCI_DEV_NONE        0xffff
#define HCI_CHANNEL_CONTROL 3

/* HIDP : le noyau prend les deux canaux L2CAP d'un appareil HID */
#define HIDPCONNADD _IOW('H', 200, int)
struct hidp_connadd_req {
    int ctrl_sock;
    int intr_sock;
    uint16_t parser;
    uint16_t rd_size;
    uint8_t *rd_data;
    uint8_t country;
    uint8_t subclass;
    uint16_t vendor;
    uint16_t product;
    uint16_t version;
    uint32_t flags;
    uint32_t idle_to;
    char name[128];
};

/* ---- API de gestion (include/net/bluetooth/mgmt.h) ------------------------ */
#define MGMT_INDEX_NONE 0xFFFF
struct mgmt_hdr {
    uint16_t opcode;
    uint16_t index;
    uint16_t len;
} __attribute__((packed));

#define MGMT_OP_READ_INDEX_LIST      0x0003
#define MGMT_OP_READ_INFO            0x0004
#define MGMT_OP_SET_POWERED          0x0005
#define MGMT_OP_SET_CONNECTABLE      0x0007
#define MGMT_OP_SET_BONDABLE         0x0009
#define MGMT_OP_SET_SSP              0x000B
#define MGMT_OP_SET_DEV_CLASS        0x000E
#define MGMT_OP_SET_LOCAL_NAME       0x000F
#define MGMT_OP_LOAD_LINK_KEYS       0x0012
#define MGMT_OP_DISCONNECT           0x0014
#define MGMT_OP_PIN_CODE_REPLY       0x0016
#define MGMT_OP_SET_IO_CAPABILITY    0x0018
#define MGMT_OP_PAIR_DEVICE          0x0019
#define MGMT_OP_CANCEL_PAIR_DEVICE   0x001A
#define MGMT_OP_UNPAIR_DEVICE        0x001B
#define MGMT_OP_USER_CONFIRM_REPLY   0x001C
#define MGMT_OP_USER_CONFIRM_NEG_REPLY 0x001D
#define MGMT_OP_START_DISCOVERY      0x0023
#define MGMT_OP_STOP_DISCOVERY       0x0024
#define MGMT_OP_CONFIRM_NAME         0x0025

#define MGMT_EV_CMD_COMPLETE         0x0001
#define MGMT_EV_CMD_STATUS           0x0002
#define MGMT_EV_INDEX_ADDED          0x0004
#define MGMT_EV_INDEX_REMOVED        0x0005
#define MGMT_EV_NEW_SETTINGS         0x0006
#define MGMT_EV_NEW_LINK_KEY         0x0009
#define MGMT_EV_DEVICE_CONNECTED     0x000B
#define MGMT_EV_DEVICE_DISCONNECTED  0x000C
#define MGMT_EV_CONNECT_FAILED       0x000D
#define MGMT_EV_PIN_CODE_REQUEST     0x000E
#define MGMT_EV_USER_CONFIRM_REQUEST 0x000F
#define MGMT_EV_USER_PASSKEY_REQUEST 0x0010
#define MGMT_EV_AUTH_FAILED          0x0011
#define MGMT_EV_DEVICE_FOUND         0x0012
#define MGMT_EV_DISCOVERING          0x0013
#define MGMT_EV_DEVICE_UNPAIRED      0x0016
#define MGMT_EV_PASSKEY_NOTIFY       0x0017

#define MGMT_SETTING_POWERED         (1u << 0)

#define MGMT_DEV_FOUND_CONFIRM_NAME  (1u << 0)

#define MGMT_STATUS_SUCCESS          0x00
#define MGMT_STATUS_ALREADY_PAIRED   0x13

#define IO_CAP_DISPLAY_YESNO         0x01

#define EIR_NAME_SHORT               0x08
#define EIR_NAME_COMPLETE            0x09
#define EIR_CLASS_OF_DEV             0x0D

#define HCI_MAX_NAME_LENGTH          248

#endif
