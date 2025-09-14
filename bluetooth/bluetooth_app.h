
// Copyright 2020-2021 Beken
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#pragma once

void bluetooth_app_init(void);
void bluetooth_app_broadcast(void);
void bluetooth_app_pairing(void);
void bluetooth_app_abs_volume(uint8_t per);
void bluetooth_app_volume_up(void);
void bluetooth_app_volume_down(void);
void bluetooth_app_play(void);
void bluetooth_app_on(void);
void bluetooth_app_off(void);
uint8_t bluetooth_app_is_on(void);
void bluetooth_gat_address(uint8_t *address);
void bluetooth_set_name(char *name);

