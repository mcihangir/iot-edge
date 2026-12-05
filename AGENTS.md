
# IoT Edge - Agent Instructions

## Project Overview

This project is an embedded IoT Edge application developed
for learning and mastering Zephyr RTOS and modern embedded
software engineering.

## Development Environment

- RTOS: Zephyr v4.3.0
- Board: STM32 NUCLEO-H563ZI
- Language: C
- IDE: VS Code with Zephyr Workbench
- Host OS: Windows
- Build System: West / CMake / Kconfig

## Learning-Oriented Development

- Prioritize learning and understanding over development speed.
- Explain relevant Zephyr concepts, APIs and macros.
- Analyze the existing implementation before proposing changes.
- Present an implementation plan before writing code.
- Wait for user approval before modifying files.
- Implement changes incrementally.
- Explain architectural decisions and alternatives.
- Avoid unnecessary complexity and overengineering.

## Coding Standards

- Use English for code, comments and documentation.
- Use SPDX-License-Identifier: Apache-2.0.
- Follow existing Doxygen file and function documentation.
- Preserve existing copyright notices.
- Keep function signatures on a single line.
- Keep complete if conditions on a single line.
- Use Zephyr Logging instead of printk.
- Follow the existing modular software architecture.
- Maintain consistent naming conventions.

## Build and Validation

- Use APIs compatible with the installed Zephyr version.
- Verify APIs against local Zephyr source code.
- Build after approved implementation changes.
- Analyze and resolve compilation errors.
- Report warnings and validation limitations.
- Do not claim hardware validation without actual testing.

## Safety and Change Management

- Do not modify files without user approval.
- Do not modify Zephyr SDK or dependency source files.
- Do not install packages without approval.
- Do not flash hardware without approval.
- Do not create Git commits or push changes without approval.
- Report all modified files and summarize changes.

## Documentation

- Maintain technical documentation under docs/.
- Keep architecture documentation consistent with implementation.
- Explain new mechanisms with practical examples and diagrams.
