#pragma once

// How much of each hour the device may transmit (M5, Q305): 10%, the limit of 869.4-869.65 MHz, band
// h1.7 of ERC/REC 70-03 Annex 1 (edition of February 2025), counted over any continuous hour
// (its Appendix 5). In thousandths of the time.
//
// A build-time constant and nothing else: no setting, file or command changes it. A development
// environment may build with another (-DMESH_AIRTIME_CAP_PERMILLE=..., for tests into a dummy load or
// through attenuators); a release can't: scripts/release_build.sh builds with RORO_RELEASE_BUILD,
// and then anything but 100 doesn't compile, so CI has nothing to sign.
#ifndef MESH_AIRTIME_CAP_PERMILLE
#define MESH_AIRTIME_CAP_PERMILLE 100
#endif

#if MESH_AIRTIME_CAP_PERMILLE < 1 || MESH_AIRTIME_CAP_PERMILLE > 1000
#error "MESH_AIRTIME_CAP_PERMILLE is in thousandths: 1 to 1000"
#endif

#if defined(RORO_RELEASE_BUILD) && MESH_AIRTIME_CAP_PERMILLE != 100
#error "A release transmits at most 10% of the time (M5, Q305): MESH_AIRTIME_CAP_PERMILLE must be 100"
#endif

// Upstream MeshCore's own pacing: after sending for T it waits T x factor, so it sends at most
// 1 / (1 + factor) of the time. Derived from the cap (9 for 10%), so MeshCore paces itself before
// the Radio Service's hard cap is ever reached. A development build may set it apart.
#if defined(RORO_RELEASE_BUILD) && defined(MESH_AIRTIME_FACTOR)
#error "A release derives MeshCore's airtime factor from the cap (M5, Q305): don't set MESH_AIRTIME_FACTOR"
#endif
