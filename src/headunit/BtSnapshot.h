#pragma once
// What the Settings > Connections page shows about Bluetooth. Built by BtBootstrap (BlueZ over D-Bus) on each nudge tick and right after a
// forget / reset; plain data, no GLib, so the UI side can include it.
#include <string>
#include <vector>

struct BtSnapshot {
    struct Dev {
        std::string name, addr;
        bool connected = false;
        int refused = 0;                      // ConnectProfile answers "br-connection-refused" since it last connected
        bool operator==(const Dev& o) const { return name == o.name && addr == o.addr && connected == o.connected && refused == o.refused; }
    };
    std::vector<Dev> phones;                  // devices bonded to the PHONE radio (sorted by address: rows do not jump)
    std::string phone_radio, vehicle_radio;   // adapter aliases ("AA-Bridge" / "Pixel")
    int vehicle_paired = -1;                  // -1 no vehicle radio, 0 vehicle radio up but nothing paired, 1 paired
    std::string vehicle_name;
    bool vehicle_connected = false;
    bool operator==(const BtSnapshot& o) const {
        return phones == o.phones && phone_radio == o.phone_radio && vehicle_radio == o.vehicle_radio && vehicle_paired == o.vehicle_paired
            && vehicle_name == o.vehicle_name && vehicle_connected == o.vehicle_connected;
    }
    bool operator!=(const BtSnapshot& o) const { return !(*this == o); }
};
