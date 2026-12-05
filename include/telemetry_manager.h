/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file telemetry_manager.h
 * @brief Application telemetry management interface.
 * @author Mehmet Cihangir
 * @date 2026-12-04
 */

#ifndef TELEMETRY_MANAGER_H_
#define TELEMETRY_MANAGER_H_

/**
 * @brief Initialize the telemetry manager.
 *
 * @details Start the statically defined telemetry thread
 *          responsible for periodic telemetry reporting.
 */
void telemetry_init(void);

#endif /* TELEMETRY_MANAGER_H_ */