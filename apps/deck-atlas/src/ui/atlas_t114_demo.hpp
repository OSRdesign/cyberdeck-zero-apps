/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase B): a T114 that is not one. HARNESS ONLY: this file and its use compile only where the
 * headless harness defines CDK_APP_DIR (the scenes and the unit test builds); the device build (scons) has neither, so no release
 * behaviour path can pretend a device exists. It is the scripted T114 and BlueZ of the unit tests (tests/fake_t114.hpp: FakeNavBle)
 * with a scenario named by DECKATLAS_T114 (demonstration mode only), tokens joined by "+":
 *   ok          connected, a 0.11 T114 with 8 waypoints (the canvas' receive preview: 2 new, 3 marks, 2 already here, 1 without position)
 *   old         the same on firmware 0.10.0 (no time: marks have no date, the amber notice)
 *   fwold       firmware 0.9.2 (no waypoints at all)
 *   connecting  the link never comes up (Connecting)       off   the T114 does not answer (Not connected)
 *   inuse       Connect says "refused" (In use by another device)   btoff  the adapter is off   unpaired  not paired   none  no T114 chosen
 *   empty       no waypoints          full  126 of 128          fullstore  128 of 128
 *   cjk         the two new waypoints get Japanese names (with ok)
 *   slow        every answer takes 450 ms (progress screens)
 *   lost        the link goes down after the 3rd put (a send)       readlost  after the 2nd write (while reading)
 *   fullreply   the second put is answered FULL (a T114 that holds fewer than its count says)
 */
#pragma once

#include "ble_types.hpp"

#include <memory>
#include <string>

namespace atlasui {

#ifdef CDK_APP_DIR
/* The scenario's backend; (lat, lon) is where the demonstration places are put round (the T114 holds two of them). */
std::unique_ptr<atlas::ble::IBleGps> make_demo_t114(const std::string &scenario, const std::string &device_name, double lat, double lon);
#endif

} // namespace atlasui
