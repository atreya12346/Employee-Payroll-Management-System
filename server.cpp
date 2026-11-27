#include <algorithm>
#include <cctype>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  typedef SOCKET sock_t;
  #define CLOSESOCK closesocket
#else
  #include <arpa/inet.h>
  #include <netinet/in.h>
  #include <sys/socket.h>
  #include <unistd.h>
  typedef int sock_t;
  #define INVALID_SOCKET (-1)
  #define CLOSESOCK close
#endif

using namespace std;

const string DATA_FILE = "data.txt";
const string PAGE_FILE = "index.html";


string str(int n)    { char b[32]; snprintf(b, sizeof b, "%d", n);   return b; }
string str(double v) { char b[64]; snprintf(b, sizeof b, "%.2f", v); return b; }

string trim(const string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

vector<string> split(const string& s, char delimiter) {
    vector<string> parts;
    string current;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == delimiter) { parts.push_back(current); current = ""; }
        else current += s[i];
    }
    parts.push_back(current);
    return parts;
}

string sanitize(const string& s) {
    string r;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        if (c != '|' && c >= 32) r += (char)c;
    }
    return trim(r);
}

string jsonEscape(const string& s) {
    string r;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"') r += "\\\"";
        else if (c == '\\') r += "\\\\";
        else if (c == '\n') r += "\\n";
        else if (c == '\r') r += "\\r";
        else if (c == '\t') r += "\\t";
        else if (c < 32) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); r += b; }
        else r += (char)c;
    }
    return r;
}
string quoted(const string& s) { return "\"" + jsonEscape(s) + "\""; }

string urlDecode(const string& s) {
    string r;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '+') r += ' ';
        else if (s[i] == '%' && i + 2 < s.size() &&
                 isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            r += (char)strtol(s.substr(i + 1, 2).c_str(), NULL, 16);
            i += 2;
        } else r += s[i];
    }
    return r;
}

typedef map<string, string> Form;      

Form parseForm(const string& s) {
    Form f;
    vector<string> pairs = split(s, '&');
    for (size_t i = 0; i < pairs.size(); i++) {
        size_t eq = pairs[i].find('=');
        if (eq == string::npos) continue;
        f[urlDecode(pairs[i].substr(0, eq))] = urlDecode(pairs[i].substr(eq + 1));
    }
    return f;
}


class PayrollException : public exception {
    string message;
public:
    explicit PayrollException(const string& m) : message(m) {}
    virtual ~PayrollException() noexcept {}
    virtual const char* what() const noexcept { return message.c_str(); }
};

string needText(const Form& f, const string& key, const string& label) {
    Form::const_iterator it = f.find(key);
    string v = (it == f.end()) ? "" : sanitize(it->second);
    if (v.empty()) throw PayrollException(label + " is required.");
    if (v.size() > 100) throw PayrollException(label + " is too long.");
    return v;
}

int needInt(const Form& f, const string& key, const string& label, int lo, int hi) {
    Form::const_iterator it = f.find(key);
    string v = (it == f.end()) ? "" : trim(it->second);
    char* end = NULL;
    long n = strtol(v.c_str(), &end, 10);
    if (v.empty() || *end != '\0' || n < lo || n > hi)
        throw PayrollException(label + " must be a whole number between " + str(lo) + " and " + str(hi) + ".");
    return (int)n;
}

double needNumber(const Form& f, const string& key, const string& label, double lo) {
    Form::const_iterator it = f.find(key);
    string v = (it == f.end()) ? "" : trim(it->second);
    char* end = NULL;
    double n = strtod(v.c_str(), &end);
    if (v.empty() || *end != '\0' || !(n >= lo && n <= 1e12))
        throw PayrollException(label + (lo > 0 ? " must be a number greater than 0."
                                               : " must be a number (0 or more)."));
    return n;
}


enum class Gender { Male, Female, Other };

string genderToString(Gender g) {
    if (g == Gender::Male) return "Male";
    if (g == Gender::Female) return "Female";
    return "Other";
}
Gender genderFromString(const string& s) {
    if (s == "Male") return Gender::Male;
    if (s == "Female") return Gender::Female;
    if (s == "Other") return Gender::Other;
    throw PayrollException("Gender must be Male, Female or Other.");
}

class Record {
public:
    virtual ~Record() {}
    virtual string toLine() const = 0;   
    virtual string toJson() const = 0;   

    friend ostream& operator<<(ostream& out, const Record& r);
};

ostream& operator<<(ostream& out, const Record& r) {
    out << r.toLine();              
    return out;
}

class Person {
protected:
    string name;
    int age;
    Gender gender;
    string phone;
    string email;
public:
    Person() : age(0), gender(Gender::Other) {}
    Person(const string& n, int a, Gender g, const string& p, const string& e)
        : name(n), age(a), gender(g), phone(p), email(e) {}

    const string& getName() const { return name; }
    int getAge() const { return age; }
    Gender getGender() const { return gender; }
    const string& getPhone() const { return phone; }
    const string& getEmail() const { return email; }
};

class Employee : public Person, public Record {
    int employeeId;
    string designation;
    int departmentId;
    double monthlyBasicSalary;
    static int nextId;               
public:
    string departmentName;          

    Employee() : employeeId(0), departmentId(0), monthlyBasicSalary(0) {}
    Employee(int id, const string& n, int a, Gender g, const string& p, const string& e,
             const string& des, int dept, double salary)
        : Person(n, a, g, p, e), employeeId(id), designation(des),
          departmentId(dept), monthlyBasicSalary(salary) {}

    static int takeNextId() { return nextId++; }                       
    static void reserveId(int used) { if (used >= nextId) nextId = used + 1; }

    int getId() const { return employeeId; }
    const string& getDesignation() const { return designation; }
    int getDepartmentId() const { return departmentId; }
    double getMonthlyBasicSalary() const { return monthlyBasicSalary; }

    virtual string toLine() const {
        return "E|" + str(employeeId) + "|" + name + "|" + str(age) + "|" + genderToString(gender) + "|" +
               phone + "|" + email + "|" + designation + "|" + str(departmentId) + "|" + str(monthlyBasicSalary);
    }
    virtual string toJson() const {
        return "{\"id\":" + str(employeeId) + ",\"name\":" + quoted(name) + ",\"age\":" + str(age) +
               ",\"gender\":" + quoted(genderToString(gender)) + ",\"phone\":" + quoted(phone) +
               ",\"email\":" + quoted(email) + ",\"designation\":" + quoted(designation) +
               ",\"departmentId\":" + str(departmentId) + ",\"departmentName\":" + quoted(departmentName) +
               ",\"salary\":" + str(monthlyBasicSalary) + "}";
    }
};
int Employee::nextId = 1001;

class Department : public Record {
    int departmentId;
    string departmentName;
    string managerName;
    vector<int> employeeIds;
    static int nextId;
public:
    Department() : departmentId(0) {}
    Department(int id, const string& n, const string& m) : departmentId(id), departmentName(n), managerName(m) {}

    static int takeNextId() { return nextId++; }
    static void reserveId(int used) { if (used >= nextId) nextId = used + 1; }

    int getId() const { return departmentId; }
    const string& getName() const { return departmentName; }

    void addEmployee(int empId) {
        if (find(employeeIds.begin(), employeeIds.end(), empId) == employeeIds.end())
            employeeIds.push_back(empId);
    }
    void removeEmployee(int empId) {
        employeeIds.erase(remove(employeeIds.begin(), employeeIds.end(), empId), employeeIds.end());
    }
    void clearEmployees() { employeeIds.clear(); }
    int getNumberOfEmployees() const { return (int)employeeIds.size(); }

    virtual string toLine() const { return "D|" + str(departmentId) + "|" + departmentName + "|" + managerName; }
    virtual string toJson() const {
        return "{\"id\":" + str(departmentId) + ",\"name\":" + quoted(departmentName) +
               ",\"manager\":" + quoted(managerName) + ",\"employees\":" + str(getNumberOfEmployees()) + "}";
    }
};
int Department::nextId = 101;

class Attendance : public Record {
    int employeeId, year, workingDays, presentDays, paidLeaves;
public:
    Attendance() : employeeId(0), year(0), workingDays(1), presentDays(0), paidLeaves(0) {}
    Attendance(int id, int y, int w, int p, int pl)
        : employeeId(id), year(y), workingDays(w), presentDays(p), paidLeaves(pl) {}

    int getEmployeeId() const { return employeeId; }
    int getYear() const { return year; }
    int getWorkingDays() const { return workingDays; }
    int getPaidDays() const { return presentDays + paidLeaves; }
    int getUnpaidLeaves() const { return workingDays - presentDays - paidLeaves; }
    double getAttendancePercentage() const { return 100.0 * presentDays / workingDays; }

    bool operator==(const Attendance& other) const {
        return employeeId == other.employeeId && year == other.year;
    }

    virtual string toLine() const {
        return "A|" + str(employeeId) + "|" + str(year) + "|" + str(workingDays) + "|" + str(presentDays) + "|" + str(paidLeaves);
    }
    virtual string toJson() const {
        return "{\"found\":true,\"employeeId\":" + str(employeeId) + ",\"year\":" + str(year) +
               ",\"workingDays\":" + str(workingDays) + ",\"presentDays\":" + str(presentDays) +
               ",\"paidLeaves\":" + str(paidLeaves) + ",\"unpaidLeaves\":" + str(getUnpaidLeaves()) +
               ",\"percentage\":" + str(getAttendancePercentage()) + "}";
    }
};

class Payroll : public Record {
    int employeeId, year;
    double earnedBasic, bonus, gross, deduction, tax, net;

    static double calculateTax(double income) {
        double t = 0;
        if (income > 600000)  t += (min(income, 1200000.0) - 600000) * 0.05;
        if (income > 1200000) t += (min(income, 1800000.0) - 1200000) * 0.15;
        if (income > 1800000) t += (income - 1800000) * 0.20;
        return t;
    }
public:
    Payroll() : employeeId(0), year(0), earnedBasic(0), bonus(0), gross(0), deduction(0), tax(0), net(0) {}
    Payroll(int id, int y) : employeeId(id), year(y), earnedBasic(0), bonus(0), gross(0), deduction(0), tax(0), net(0) {}
    Payroll(int id, int y, double e, double b, double g, double d, double t, double n)
        : employeeId(id), year(y), earnedBasic(e), bonus(b), gross(g), deduction(d), tax(t), net(n) {}

    int getEmployeeId() const { return employeeId; }
    int getYear() const { return year; }

    bool operator==(const Payroll& other) const {
        return employeeId == other.employeeId && year == other.year;
    }

    void calculate(const Employee& e, const Attendance& a, double bonusAmount) {
        double fullAnnual = e.getMonthlyBasicSalary() * 12;
        earnedBasic = fullAnnual * a.getPaidDays() / a.getWorkingDays();
        bonus = bonusAmount;
        gross = earnedBasic + bonus;
        deduction = 0.12 * earnedBasic;
        tax = calculateTax(gross);
        net = gross - deduction - tax;
    }

    virtual string toLine() const {
        return "P|" + str(employeeId) + "|" + str(year) + "|" + str(earnedBasic) + "|" + str(bonus) + "|" +
               str(gross) + "|" + str(deduction) + "|" + str(tax) + "|" + str(net);
    }
    string payslipJson(const Employee& e) const {
        return "{\"found\":true,\"employeeId\":" + str(employeeId) + ",\"name\":" + quoted(e.getName()) +
               ",\"designation\":" + quoted(e.getDesignation()) + ",\"year\":" + str(year) +
               ",\"earnedBasic\":" + str(earnedBasic) + ",\"bonus\":" + str(bonus) + ",\"gross\":" + str(gross) +
               ",\"deduction\":" + str(deduction) + ",\"tax\":" + str(tax) + ",\"net\":" + str(net) + "}";
    }
    virtual string toJson() const { return "{\"employeeId\":" + str(employeeId) + ",\"year\":" + str(year) + "}"; }
};

template <class T>
int findIndexById(const vector<T>& list, int id) {
    for (size_t i = 0; i < list.size(); i++)
        if (list[i].getId() == id) return (int)i;
    return -1;
}


class PayrollSystem {
    vector<Employee> employees;
    vector<Department> departments;
    vector<Attendance> attendances;
    vector<Payroll> payrolls;

    Employee* findEmployee(int id) {
        int i = findIndexById(employees, id);
        return (i < 0) ? NULL : &employees[i];
    }
    Department* findDepartment(int id) {
        int i = findIndexById(departments, id);
        return (i < 0) ? NULL : &departments[i];
    }
    Attendance* findAttendance(int id, int year) {
        Attendance key(id, year, 1, 0, 0);
        for (size_t i = 0; i < attendances.size(); i++)
            if (attendances[i] == key) return &attendances[i];      
        return NULL;
    }
    Payroll* findPayroll(int id, int year) {
        Payroll key(id, year);
        for (size_t i = 0; i < payrolls.size(); i++)
            if (payrolls[i] == key) return &payrolls[i];
        return NULL;
    }

    void rebuildLists() {
        for (size_t i = 0; i < departments.size(); i++) departments[i].clearEmployees();
        for (size_t i = 0; i < employees.size(); i++) {
            Department* d = findDepartment(employees[i].getDepartmentId());
            if (d != NULL) { d->addEmployee(employees[i].getId()); employees[i].departmentName = d->getName(); }
            else employees[i].departmentName = "";
        }
    }

    void save() {
        vector<const Record*> all;
        for (size_t i = 0; i < departments.size(); i++) all.push_back(&departments[i]);
        for (size_t i = 0; i < employees.size(); i++)   all.push_back(&employees[i]);
        for (size_t i = 0; i < attendances.size(); i++) all.push_back(&attendances[i]);
        for (size_t i = 0; i < payrolls.size(); i++)    all.push_back(&payrolls[i]);

        ofstream out;
        out.open(DATA_FILE.c_str());
        if (!out.is_open()) throw PayrollException("Could not open " + DATA_FILE + " for writing.");
        for (size_t i = 0; i < all.size(); i++) out << *all[i] << "\n";   
        out.close();
    }

    Employee buildEmployee(int id, const Form& f) {
        string name = needText(f, "name", "Name");
        int age = needInt(f, "age", "Age", 18, 65);
        Form::const_iterator g = f.find("gender");
        Gender gender = genderFromString(g == f.end() ? "" : trim(g->second));
        string phone = needText(f, "phone", "Phone");
        string email = needText(f, "email", "Email");
        string designation = needText(f, "designation", "Designation");
        int dept = needInt(f, "departmentId", "Department", 1, 1000000000);
        if (findDepartment(dept) == NULL) throw PayrollException("Selected department does not exist.");
        double salary = needNumber(f, "salary", "Monthly basic salary", 0.01);
        return Employee(id, name, age, gender, phone, email, designation, dept, salary);
    }

public:
    void load() {
        ifstream in;
        in.open(DATA_FILE.c_str());
        if (!in.is_open()) return;                
        string line;
        while (getline(in, line)) {
            line = trim(line);
            if (line.empty()) continue;
            vector<string> f = split(line, '|');
            if (f[0] == "D" && f.size() >= 4) {
                Department d(atoi(f[1].c_str()), f[2], f[3]);
                departments.push_back(d);
                Department::reserveId(d.getId());
            } else if (f[0] == "E" && f.size() >= 10) {
                Gender g = Gender::Other;
                try { g = genderFromString(f[4]); } catch (PayrollException&) { /* keep default */ }
                Employee e(atoi(f[1].c_str()), f[2], atoi(f[3].c_str()), g, f[5], f[6], f[7],
                           atoi(f[8].c_str()), atof(f[9].c_str()));
                employees.push_back(e);
                Employee::reserveId(e.getId());
            } else if (f[0] == "A" && f.size() >= 6) {
                int w = atoi(f[3].c_str());
                if (w > 0) attendances.push_back(Attendance(atoi(f[1].c_str()), atoi(f[2].c_str()), w,
                                                            atoi(f[4].c_str()), atoi(f[5].c_str())));
            } else if (f[0] == "P" && f.size() >= 9) {
                payrolls.push_back(Payroll(atoi(f[1].c_str()), atoi(f[2].c_str()), atof(f[3].c_str()),
                                           atof(f[4].c_str()), atof(f[5].c_str()), atof(f[6].c_str()),
                                           atof(f[7].c_str()), atof(f[8].c_str())));
            }
        }
        in.close();
        rebuildLists();
    }

    string departmentsJson() const {
        string s = "[";
        for (size_t i = 0; i < departments.size(); i++) {
            if (i > 0) s += ",";
            s += departments[i].toJson();
        }
        return s + "]";
    }
    string employeesJson() const {
        string s = "[";
        for (size_t i = 0; i < employees.size(); i++) {
            if (i > 0) s += ",";
            s += employees[i].toJson();
        }
        return s + "]";
    }
    string attendanceJson(int id, int year) {
        Attendance* a = findAttendance(id, year);
        return a == NULL ? "{\"found\":false}" : a->toJson();
    }
    string payslipJson(int id, int year) {
        Employee* e = findEmployee(id);
        Payroll* p = findPayroll(id, year);
        if (e == NULL || p == NULL) return "{\"found\":false}";
        return p->payslipJson(*e);
    }

    void addDepartment(const Form& f) {
        string name = needText(f, "name", "Department name");
        string manager = needText(f, "manager", "Manager name");
        departments.push_back(Department(Department::takeNextId(), name, manager));
        save();
    }

    void addEmployee(const Form& f) {
        Employee e = buildEmployee(0, f);                      
        e = buildEmployee(Employee::takeNextId(), f);          
        employees.push_back(e);
        rebuildLists();
        save();
    }

    void updateEmployee(const Form& f) {
        int id = needInt(f, "id", "Employee ID", 1, 1000000000);
        int index = findIndexById(employees, id);
        if (index < 0) throw PayrollException("Employee not found.");
        employees[index] = buildEmployee(id, f);               
        rebuildLists();
        save();
    }

    void deleteEmployee(const Form& f) {
        int id = needInt(f, "id", "Employee ID", 1, 1000000000);
        int index = findIndexById(employees, id);
        if (index < 0) throw PayrollException("Employee not found.");
        employees.erase(employees.begin() + index);
        for (int i = (int)attendances.size() - 1; i >= 0; i--)
            if (attendances[i].getEmployeeId() == id) attendances.erase(attendances.begin() + i);
        for (int i = (int)payrolls.size() - 1; i >= 0; i--)
            if (payrolls[i].getEmployeeId() == id) payrolls.erase(payrolls.begin() + i);
        rebuildLists();
        save();
    }

    void recordAttendance(const Form& f) {
        int id = needInt(f, "id", "Employee", 1, 1000000000);
        if (findEmployee(id) == NULL) throw PayrollException("Employee not found.");
        int year = needInt(f, "year", "Year", 1900, 2200);
        int working = needInt(f, "workingDays", "Working days", 1, 366);
        int present = needInt(f, "presentDays", "Present days", 0, working);
        int paid = needInt(f, "paidLeaves", "Paid leave days", 0, working);
        if (present + paid > working)
            throw PayrollException("Present days + paid leave days cannot exceed working days.");
        Attendance record(id, year, working, present, paid);
        Attendance* existing = findAttendance(id, year);
        if (existing != NULL) *existing = record;
        else attendances.push_back(record);
        save();
    }

    void calculatePayroll(const Form& f) {
        int id = needInt(f, "id", "Employee", 1, 1000000000);
        Employee* e = findEmployee(id);
        if (e == NULL) throw PayrollException("Employee not found.");
        int year = needInt(f, "year", "Year", 1900, 2200);
        double bonus = needNumber(f, "bonus", "Bonus", 0);
        Attendance* a = findAttendance(id, year);
        if (a == NULL) throw PayrollException("Record attendance for " + str(year) + " before calculating payroll.");
        Payroll* p = findPayroll(id, year);
        if (p == NULL) { payrolls.push_back(Payroll(id, year)); p = &payrolls.back(); }
        p->calculate(*e, *a, bonus);
        save();
    }
};


struct Request {
    string method, path, body;
    Form query, form;
    map<string, string> headers;       
};

string statusText(int code) {
    if (code == 200) return "OK";
    if (code == 400) return "Bad Request";
    if (code == 403) return "Forbidden";
    if (code == 404) return "Not Found";
    if (code == 405) return "Method Not Allowed";
    return "Error";
}

string httpResponse(int code, const string& type, const string& body) {
    return "HTTP/1.1 " + str(code) + " " + statusText(code) + "\r\n" +
           "Content-Type: " + type + "\r\n" +
           "Content-Length: " + str((int)body.size()) + "\r\n" +
           "Cache-Control: no-store\r\n" +
           "X-Content-Type-Options: nosniff\r\n" +
           "Connection: close\r\n\r\n" + body;
}

string jsonOk() { return "{\"ok\":true}"; }
string jsonError(const string& m) { return "{\"ok\":false,\"error\":" + quoted(m) + "}"; }

string servePage() {
    ifstream in;
    in.open(PAGE_FILE.c_str(), ios::binary);
    if (!in.is_open())
        return httpResponse(404, "text/plain", "index.html not found. Keep it in the same folder as the server and run the server from that folder.");
    string content((istreambuf_iterator<char>(in)), istreambuf_iterator<char>());
    in.close();
    return httpResponse(200, "text/html; charset=utf-8", content);
}

string handle(PayrollSystem& sys, const Request& r) {
    const string JSON = "application/json; charset=utf-8";

    if (r.path.compare(0, 5, "/api/") != 0) {
        if (r.method != "GET") return httpResponse(405, "text/plain", "Method not allowed");
        if (r.path == "/" || r.path == "/index.html") return servePage();
        return httpResponse(404, "text/plain", "Not found");
    }

    if (r.method == "POST") {
        map<string, string>::const_iterator o = r.headers.find("origin");
        if (o != r.headers.end() && o->second.find("://localhost") == string::npos &&
            o->second.find("://127.0.0.1") == string::npos)
            return httpResponse(403, JSON, jsonError("Cross-origin request blocked."));
    }

    try {
        if (r.method == "GET") {
            if (r.path == "/api/departments") return httpResponse(200, JSON, sys.departmentsJson());
            if (r.path == "/api/employees")   return httpResponse(200, JSON, sys.employeesJson());
            if (r.path == "/api/attendance" || r.path == "/api/payslip") {
                int id = needInt(r.query, "id", "Employee", 1, 1000000000);
                int year = needInt(r.query, "year", "Year", 1900, 2200);
                return httpResponse(200, JSON, r.path == "/api/attendance" ? sys.attendanceJson(id, year)
                                                                           : sys.payslipJson(id, year));
            }
        } else if (r.method == "POST") {
            if      (r.path == "/api/departments/add")  sys.addDepartment(r.form);
            else if (r.path == "/api/employees/add")    sys.addEmployee(r.form);
            else if (r.path == "/api/employees/update") sys.updateEmployee(r.form);
            else if (r.path == "/api/employees/delete") sys.deleteEmployee(r.form);
            else if (r.path == "/api/attendance/save")  sys.recordAttendance(r.form);
            else if (r.path == "/api/payroll/calculate") sys.calculatePayroll(r.form);
            else return httpResponse(404, JSON, jsonError("Unknown endpoint."));
            return httpResponse(200, JSON, jsonOk());
        } else {
            return httpResponse(405, JSON, jsonError("Method not allowed."));
        }
    }
    catch (PayrollException& e) {                       
        return httpResponse(400, JSON, jsonError(e.what()));
    }
    catch (exception& e) {                              
        return httpResponse(400, JSON, jsonError(e.what()));
    }
    return httpResponse(404, JSON, jsonError("Unknown endpoint."));
}

bool parseRequest(sock_t c, Request& r) {
    string buffer;
    char chunk[4096];
    size_t headEnd = string::npos;
    while (headEnd == string::npos) {
        int n = recv(c, chunk, sizeof chunk, 0);
        if (n <= 0 || buffer.size() > 65536) return false;
        buffer.append(chunk, n);
        headEnd = buffer.find("\r\n\r\n");
    }
    string head = buffer.substr(0, headEnd);

    size_t pos = head.find("\r\n");
    vector<string> first = split(head.substr(0, pos), ' ');
    if (first.size() < 2) return false;
    r.method = first[0];
    string target = first[1];

    while (pos != string::npos && pos < head.size()) {
        pos += 2;
        size_t next = head.find("\r\n", pos);
        string line = head.substr(pos, next == string::npos ? string::npos : next - pos);
        size_t colon = line.find(':');
        if (colon != string::npos) {
            string key = line.substr(0, colon);
            transform(key.begin(), key.end(), key.begin(), ::tolower);
            r.headers[key] = trim(line.substr(colon + 1));
        }
        pos = next;
    }

    size_t q = target.find('?');
    r.path = urlDecode(target.substr(0, q));
    if (q != string::npos) r.query = parseForm(target.substr(q + 1));

    long length = 0;
    if (r.headers.count("content-length")) length = atol(r.headers["content-length"].c_str());
    if (length < 0 || length > 1000000) return false;
    r.body = buffer.substr(headEnd + 4);
    while ((long)r.body.size() < length) {
        int n = recv(c, chunk, sizeof chunk, 0);
        if (n <= 0) return false;
        r.body.append(chunk, n);
    }
    r.body.resize(length);
    r.form = parseForm(r.body);
    return true;
}

void sendAll(sock_t c, const string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        int n = send(c, data.data() + sent, (int)(data.size() - sent), 0);
        if (n <= 0) return;
        sent += n;
    }
}

void openBrowser(int port) {
    string url = "http://localhost:" + str(port);
#ifdef _WIN32
    string cmd = "start \"\" \"" + url + "\"";
#elif defined(__APPLE__)
    string cmd = "open \"" + url + "\" >/dev/null 2>&1 &";
#else
    string cmd = "xdg-open \"" + url + "\" >/dev/null 2>&1 &";
#endif
    int result = system(cmd.c_str());
    (void)result;
}

int main(int argc, char** argv) {
    int port = 8080;
    bool autoOpen = true;
    for (int i = 1; i < argc; i++) {
        if (string(argv[i]) == "--no-open") autoOpen = false;
        else port = atoi(argv[i]);
    }
    if (port < 1 || port > 65535) { cerr << "Invalid port.\n"; return 1; }

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { cerr << "WSAStartup failed.\n"; return 1; }
#else
    signal(SIGPIPE, SIG_IGN);
#endif

    PayrollSystem payrollSystem;
    payrollSystem.load();

    sock_t server = socket(AF_INET, SOCK_STREAM, 0);
    if (server == INVALID_SOCKET) { cerr << "Could not create socket.\n"; return 1; }
    int yes = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof yes);

    sockaddr_in address;
    memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_port = htons((unsigned short)port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(server, (sockaddr*)&address, sizeof address) < 0 || listen(server, 16) < 0) {
        cerr << "Could not listen on port " << port << " (already in use? try another port).\n";
        return 1;
    }

    cout << "Payroll server running.  Open  http://localhost:" << port << "  in your browser.\n"
         << "Data file: " << DATA_FILE << "   (press Ctrl+C to stop)\n";
    if (autoOpen) openBrowser(port);

    while (true) {
        sock_t client = accept(server, NULL, NULL);
        if (client == INVALID_SOCKET) continue;
        Request request;
        if (parseRequest(client, request)) sendAll(client, handle(payrollSystem, request));
        CLOSESOCK(client);
    }
}
