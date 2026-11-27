# PayrollPro – Employee Payroll Management System

A lightweight, self-contained payroll management app. The backend is a **single-file C++ HTTP server** (no external libraries or frameworks), and the frontend is a **single-file HTML/CSS/JS dashboard**. Everything runs locally and data is stored in a plain text file.

## Features

- **Departments** – create departments with a manager and see the employee count for each
- **Employees** – add, edit, delete and search employee records (name, age, gender, phone, email, designation, department, monthly basic salary)
- **Attendance** – record annual attendance (working days, present days, paid leaves) with unpaid leave and attendance % calculated automatically
- **Payroll** – calculate annual payroll with bonus, PF deduction and tax, then view and print a payslip
- **Responsive UI** – sidebar dashboard with light/dark mode (follows your system theme), toast notifications and print-friendly payslips
- **Persistent storage** – all data is saved to `data.txt` and reloaded on startup
- **Cross-platform** – builds on Windows, Linux and macOS

## Project Structure

```
.
├── server.cpp    # C++ backend: HTTP server, data model, payroll logic, storage
├── index.html    # Frontend: UI, styles and client-side logic
└── data.txt      # Auto-created on first save (your data)
```

## Getting Started

### Prerequisites

- A C++11 (or newer) compiler: `g++`, `clang++` or MSVC
- A modern web browser

### Build

**Linux / macOS**
```bash
g++ -std=c++11 -O2 server.cpp -o payroll_server
```

**Windows (MinGW)**
```bash
g++ -std=c++11 -O2 server.cpp -o payroll_server.exe -lws2_32
```

### Run

Run the server **from the folder that contains `index.html`**:

```bash
./payroll_server            # Linux / macOS
payroll_server.exe          # Windows
```

The app opens automatically in your browser at **http://localhost:8080**.

**Options**

| Option | Description |
|---|---|
| `<port>` | Use a custom port, e.g. `./payroll_server 9000` |
| `--no-open` | Don't open the browser automatically |


## How Payroll Is Calculated

| Item | Formula |
|---|---|
| Earned basic | `monthly basic × 12 × (present days + paid leaves) ÷ working days` |
| Gross salary | `earned basic + bonus` |
| PF deduction | `12% of earned basic` |
| Tax | Progressive slabs on gross salary (see below) |
| **Net salary** | `gross − PF deduction − tax` |

**Illustrative tax slabs (annual gross)**

| Income | Rate |
|---|---|
| Up to 6,00,000 | Nil |
| 6,00,001 – 12,00,000 | 5% |
| 12,00,001 – 18,00,000 | 15% |
| Above 18,00,000 | 20% |

> These slabs are for demonstration only and are not an accurate representation of current tax law.

## API Reference

All endpoints are served by the C++ server. `POST` bodies are `application/x-www-form-urlencoded`; responses are JSON.

| Method | Endpoint | Description |
|---|---|---|
| GET | `/api/departments` | List departments |
| GET | `/api/employees` | List employees |
| GET | `/api/attendance?id=&year=` | Get attendance for an employee and year |
| GET | `/api/payslip?id=&year=` | Get a calculated payslip |
| POST | `/api/departments/add` | Add a department (`name`, `manager`) |
| POST | `/api/employees/add` | Add an employee |
| POST | `/api/employees/update` | Update an employee |
| POST | `/api/employees/delete` | Delete an employee and their records |
| POST | `/api/attendance/save` | Create/update attendance (`id`, `year`, `workingDays`, `presentDays`, `paidLeaves`) |
| POST | `/api/payroll/calculate` | Calculate payroll (`id`, `year`, `bonus`) |

Errors return HTTP `400` with `{"ok": false, "error": "..."}`.

## Data Storage

Data is stored in `data.txt` as pipe-delimited lines, one record per line:

```
D|departmentId|name|manager
E|id|name|age|gender|phone|email|designation|departmentId|salary
A|employeeId|year|workingDays|presentDays|paidLeaves
P|employeeId|year|earnedBasic|bonus|gross|deduction|tax|net
```


## Implementation Highlights

The backend is a good example of core C++ and OOP concepts in a real project:

- **Inheritance & polymorphism** – `Employee` inherits from `Person` and the abstract `Record` interface; `Department`, `Attendance` and `Payroll` also implement `Record` (`toLine()` / `toJson()`)
- **Operator overloading** – `operator<<` for writing records, `operator==` for matching attendance and payroll entries
- **Templates** – generic `findIndexById<T>()` lookup
- **Custom exceptions** – `PayrollException` for validation errors
- **Static members** – auto-incrementing employee (from 1001) and department (from 101) IDs
- **`enum class`** – type-safe `Gender`
- **Raw sockets** – hand-written HTTP request parser and response builder using Winsock/POSIX sockets


## Limitations / Ideas for Improvement

- Add authentication and role-based access
- Replace the text file with SQLite or another database
- Monthly (rather than annual) payroll and payslip PDF export
- Configurable tax slabs and PF rate
- Multi-threaded request handling
