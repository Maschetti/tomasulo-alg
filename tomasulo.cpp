#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <iomanip>
#include <algorithm>
#include <cmath>

using namespace std;

enum OpType
{
    OP_LD,
    OP_SD,
    OP_ADD,
    OP_SUB,
    OP_MUL,
    OP_DIV,
    OP_NONE
};

int LAT_LD = 2;
int LAT_SD = 2;
int LAT_ADD = 2;
int LAT_SUB = 2;
int LAT_MUL = 10;
int LAT_DIV = 40;

int latencyOf(OpType op)
{
    switch (op)
    {
    case OP_LD:
        return LAT_LD;
    case OP_SD:
        return LAT_SD;
    case OP_ADD:
        return LAT_ADD;
    case OP_SUB:
        return LAT_SUB;
    case OP_MUL:
        return LAT_MUL;
    case OP_DIV:
        return LAT_DIV;
    default:
        return 1;
    }
}

string opName(OpType op)
{
    switch (op)
    {
    case OP_LD:
        return "LD";
    case OP_SD:
        return "SD";
    case OP_ADD:
        return "ADD";
    case OP_SUB:
        return "SUB";
    case OP_MUL:
        return "MUL";
    case OP_DIV:
        return "DIV";
    default:
        return "-";
    }
}

struct Instruction
{
    OpType op = OP_NONE;
    string dest;
    string src1, src2;
    string base;
    string sdata;
    int imm = 0;
    string text;

    int cIssue = 0, cExecStart = 0, cExecEnd = 0, cWrite = 0;
};

struct RS
{
    string name;
    bool busy = false;
    OpType op = OP_NONE;

    double Vj = 0, Vk = 0;
    string Qj = "", Qk = "";

    long A = 0;
    bool addrDone = false;

    int instrIndex = -1;

    bool started = false;
    int remaining = 0;
    int execEndCycle = -1;
    bool resultReady = false;
    double result = 0;
};

struct Tomasulo
{
    vector<Instruction> prog;

    vector<RS> addRS;
    vector<RS> mulRS;
    vector<RS> loadB;
    vector<RS> storeB;

    map<string, double> regVal;
    map<string, string> regQi;
    map<long, double> mem;

    vector<string> usedRegs;
    set<string> usedRegSet;
    set<long> usedMem;

    int issuedCount = 0;
    bool stepMode = false;

    void init()
    {
        auto mk = [](const string &base, int n, vector<RS> &v)
        {
            for (int i = 1; i <= n; ++i)
            {
                RS r;
                r.name = base + to_string(i);
                v.push_back(r);
            }
        };
        mk("Add", 3, addRS);
        mk("Mult", 2, mulRS);
        mk("Load", 3, loadB);
        mk("Store", 3, storeB);
    }

    void touchReg(const string &r)
    {
        if (r.empty())
            return;
        if (!usedRegSet.count(r))
        {
            usedRegSet.insert(r);
            usedRegs.push_back(r);
        }
        if (!regVal.count(r))
            regVal[r] = 0.0;
        if (!regQi.count(r))
            regQi[r] = "";
    }

    vector<RS *> allStations()
    {
        vector<RS *> v;
        for (auto &r : loadB)
            v.push_back(&r);
        for (auto &r : storeB)
            v.push_back(&r);
        for (auto &r : addRS)
            v.push_back(&r);
        for (auto &r : mulRS)
            v.push_back(&r);
        return v;
    }

    void executeStep(int cycle)
    {
        for (RS *r : allStations())
        {
            if (!r->busy)
                continue;
            Instruction &ins = prog[r->instrIndex];

            bool readyToStart;
            if (r->op == OP_LD || r->op == OP_SD)
                readyToStart = (r->Qj == "");
            else
                readyToStart = (r->Qj == "" && r->Qk == "");

            bool issuedEarlier = (ins.cIssue != 0 && ins.cIssue < cycle);

            if (!r->started && readyToStart && issuedEarlier)
            {

                if ((r->op == OP_LD || r->op == OP_SD) && !r->addrDone)
                {
                    r->A = ins.imm + (long)llround(r->Vj);
                    r->addrDone = true;
                }
                r->started = true;
                r->remaining = latencyOf(r->op);
                ins.cExecStart = cycle;
            }

            if (r->started && r->remaining > 0)
            {
                r->remaining--;
                if (r->remaining == 0)
                {
                    r->execEndCycle = cycle;
                    ins.cExecEnd = cycle;
                    computeResult(*r);
                    r->resultReady = true;
                }
            }
        }
    }

    void computeResult(RS &r)
    {
        switch (r.op)
        {
        case OP_ADD:
            r.result = r.Vj + r.Vk;
            break;
        case OP_SUB:
            r.result = r.Vj - r.Vk;
            break;
        case OP_MUL:
            r.result = r.Vj * r.Vk;
            break;
        case OP_DIV:
            r.result = (r.Vk != 0.0) ? (r.Vj / r.Vk) : 0.0;
            break;
        case OP_LD:
            r.result = mem.count(r.A) ? mem[r.A] : 0.0;
            break;
        case OP_SD:
            r.result = 0.0;
            break;
        default:
            break;
        }
    }

    void writeStep(int cycle)
    {

        for (RS *r : allStations())
        {
            if (!r->busy || r->op != OP_SD)
                continue;
            if (r->resultReady && r->execEndCycle < cycle && r->Qk == "")
            {
                mem[r->A] = r->Vk;
                usedMem.insert(r->A);
                prog[r->instrIndex].cWrite = cycle;
                freeStation(*r);
            }
        }

        RS *chosen = nullptr;
        for (RS *r : allStations())
        {
            if (!r->busy || r->op == OP_SD)
                continue;
            if (r->resultReady && r->execEndCycle < cycle)
            {
                if (!chosen || r->instrIndex < chosen->instrIndex)
                    chosen = r;
            }
        }
        if (chosen)
        {
            string tag = chosen->name;
            double val = chosen->result;
            prog[chosen->instrIndex].cWrite = cycle;

            for (RS *r : allStations())
            {
                if (!r->busy)
                    continue;
                if (r->Qj == tag)
                {
                    r->Vj = val;
                    r->Qj = "";
                }
                if (r->Qk == tag)
                {
                    r->Vk = val;
                    r->Qk = "";
                }
            }

            for (auto &kv : regQi)
            {
                if (kv.second == tag)
                {
                    regVal[kv.first] = val;
                    kv.second = "";
                }
            }
            freeStation(*chosen);
        }
    }

    void freeStation(RS &r)
    {
        r = RS();
    }

    void fixNames()
    {
        for (size_t i = 0; i < addRS.size(); ++i)
            addRS[i].name = "Add" + to_string(i + 1);
        for (size_t i = 0; i < mulRS.size(); ++i)
            mulRS[i].name = "Mult" + to_string(i + 1);
        for (size_t i = 0; i < loadB.size(); ++i)
            loadB[i].name = "Load" + to_string(i + 1);
        for (size_t i = 0; i < storeB.size(); ++i)
            storeB[i].name = "Store" + to_string(i + 1);
    }

    void issueStep(int cycle)
    {
        if (issuedCount >= (int)prog.size())
            return;
        int idx = issuedCount;
        Instruction &ins = prog[idx];

        vector<RS> *pool = nullptr;
        switch (ins.op)
        {
        case OP_LD:
            pool = &loadB;
            break;
        case OP_SD:
            pool = &storeB;
            break;
        case OP_ADD:
        case OP_SUB:
            pool = &addRS;
            break;
        case OP_MUL:
        case OP_DIV:
            pool = &mulRS;
            break;
        default:
            return;
        }

        RS *free = nullptr;
        for (auto &r : *pool)
            if (!r.busy)
            {
                free = &r;
                break;
            }
        if (!free)
            return;

        free->busy = true;
        free->op = ins.op;
        free->instrIndex = idx;
        free->started = false;
        free->resultReady = false;
        free->addrDone = false;
        free->execEndCycle = -1;
        ins.cIssue = cycle;

        if (ins.op == OP_LD)
        {

            setOperandJ(*free, ins.base);
            free->A = ins.imm;
            regQi[ins.dest] = free->name;
        }
        else if (ins.op == OP_SD)
        {
            setOperandJ(*free, ins.base);
            setOperandK(*free, ins.sdata);
            free->A = ins.imm;
        }
        else
        {
            setOperandJ(*free, ins.src1);
            setOperandK(*free, ins.src2);
            regQi[ins.dest] = free->name;
        }

        issuedCount++;
    }

    void setOperandJ(RS &r, const string &reg)
    {
        if (regQi[reg] == "")
        {
            r.Vj = regVal[reg];
            r.Qj = "";
        }
        else
        {
            r.Qj = regQi[reg];
        }
    }
    void setOperandK(RS &r, const string &reg)
    {
        if (regQi[reg] == "")
        {
            r.Vk = regVal[reg];
            r.Qk = "";
        }
        else
        {
            r.Qk = regQi[reg];
        }
    }

    bool allDone()
    {
        if (issuedCount < (int)prog.size())
            return false;
        for (RS *r : allStations())
            if (r->busy)
                return false;
        return true;
    }

    string fmtV(double v)
    {
        ostringstream os;
        os << fixed << setprecision(2) << v;
        return os.str();
    }

    void printStations(const string &title, vector<RS> &pool, bool isAddOrMul)
    {
        cout << title << "\n";
        if (isAddOrMul)
        {
            cout << "  " << left
                 << setw(8) << "Nome" << setw(6) << "Busy" << setw(6) << "Op"
                 << setw(12) << "Vj" << setw(12) << "Vk"
                 << setw(8) << "Qj" << setw(8) << "Qk" << "\n";
            for (auto &r : pool)
            {
                cout << "  " << left << setw(8) << r.name
                     << setw(6) << (r.busy ? "sim" : "nao")
                     << setw(6) << (r.busy ? opName(r.op) : "-")
                     << setw(12) << (r.busy && r.Qj == "" ? fmtV(r.Vj) : "-")
                     << setw(12) << (r.busy && r.Qk == "" ? fmtV(r.Vk) : "-")
                     << setw(8) << (r.busy && r.Qj != "" ? r.Qj : "-")
                     << setw(8) << (r.busy && r.Qk != "" ? r.Qk : "-")
                     << "\n";
            }
        }
        else
        {

            cout << "  " << left
                 << setw(8) << "Nome" << setw(6) << "Busy"
                 << setw(12) << "A(end)" << setw(12) << "Vk(dado)" << setw(10) << "Qk" << "\n";
            for (auto &r : pool)
            {
                cout << "  " << left << setw(8) << r.name
                     << setw(6) << (r.busy ? "sim" : "nao")
                     << setw(12) << (r.busy ? to_string(r.A) : "-")
                     << setw(12) << (r.busy && r.op == OP_SD && r.Qk == "" ? fmtV(r.Vk) : "-")
                     << setw(10) << (r.busy && r.op == OP_SD && r.Qk != "" ? r.Qk : "-")
                     << "\n";
            }
        }
    }

    void printRegisterStatus()
    {
        cout << "Status dos Registradores (Qi):\n  ";
        int c = 0;
        for (auto &reg : usedRegs)
        {
            cout << left << setw(6) << reg << "[" << setw(6)
                 << (regQi[reg] == "" ? "ready" : regQi[reg]) << "] ";
            if (++c % 4 == 0)
                cout << "\n  ";
        }
        cout << "\n";
    }

    void printInstrTiming()
    {
        cout << "Tabela de Instrucoes (timing):\n";
        cout << "  " << left << setw(22) << "Instrucao"
             << setw(8) << "Issue" << setw(12) << "Execute" << setw(8) << "Write" << "\n";
        for (auto &ins : prog)
        {
            string exec = "-";
            if (ins.cExecStart)
            {
                exec = to_string(ins.cExecStart);
                if (ins.cExecEnd)
                    exec += "-" + to_string(ins.cExecEnd);
            }
            cout << "  " << left << setw(22) << ins.text
                 << setw(8) << (ins.cIssue ? to_string(ins.cIssue) : "-")
                 << setw(12) << exec
                 << setw(8) << (ins.cWrite ? to_string(ins.cWrite) : "-")
                 << "\n";
        }
    }

    void printState(int cycle)
    {
        cout << "\n";
        cout << "================================ CICLO " << cycle
             << " ================================\n";
        printInstrTiming();
        cout << "\n";
        printStations("Estacoes de Reserva (Add/Sub):", addRS, true);
        cout << "\n";
        printStations("Estacoes de Reserva (Mult/Div):", mulRS, true);
        cout << "\n";
        printStations("Buffers de Load:", loadB, false);
        cout << "\n";
        printStations("Buffers de Store:", storeB, false);
        cout << "\n";
        printRegisterStatus();
    }

    void run()
    {
        int cycle = 0;
        const int MAXC = 100000;
        int lastProgress = 0;

        while (!allDone() && cycle < MAXC)
        {
            cycle++;

            executeStep(cycle);
            writeStep(cycle);
            fixNames();
            issueStep(cycle);

            printState(cycle);

            if (stepMode)
            {
                cout << "\n[Enter] avanca para o proximo ciclo, 'q'+Enter para rodar ate o fim: ";
                string line;
                getline(cin, line);
                if (!line.empty() && (line[0] == 'q' || line[0] == 'Q'))
                    stepMode = false;
            }

            int prog2 = issuedCount;
            for (RS *r : allStations())
                if (r->busy && r->resultReady)
                    prog2++;
            if (prog2 != lastProgress)
                lastProgress = prog2;
        }

        printFinal(cycle);
    }

    void printFinal(int cycle)
    {
        cout << "\n";
        cout << "########################################################\n";
        cout << "#  SIMULACAO CONCLUIDA em " << cycle << " ciclos\n";
        cout << "########################################################\n\n";
        printInstrTiming();
        cout << "\nValores Finais dos Registradores:\n";
        for (auto &reg : usedRegs)
            cout << "  " << left << setw(6) << reg << " = " << fmtV(regVal[reg]) << "\n";
        if (!usedMem.empty())
        {
            cout << "\nMemoria (posicoes acessadas):\n";
            for (long a : usedMem)
                cout << "  MEM[" << a << "] = " << fmtV(mem.count(a) ? mem[a] : 0.0) << "\n";
        }
    }
};

OpType parseOp(string s)
{
    for (auto &c : s)
        c = toupper(c);

    if (s == "LD" || s == "L.D" || s == "LW" || s == "LOAD")
        return OP_LD;
    if (s == "SD" || s == "S.D" || s == "SW" || s == "STORE")
        return OP_SD;
    if (s == "ADD" || s == "ADDD" || s == "ADD.D" || s == "FADD")
        return OP_ADD;
    if (s == "SUB" || s == "SUBD" || s == "SUB.D" || s == "FSUB")
        return OP_SUB;
    if (s == "MUL" || s == "MULD" || s == "MUL.D" || s == "MULT" || s == "FMUL")
        return OP_MUL;
    if (s == "DIV" || s == "DIVD" || s == "DIV.D" || s == "FDIV")
        return OP_DIV;
    return OP_NONE;
}

vector<string> tokenize(string line)
{

    for (auto &c : line)
        if (c == ',' || c == '(' || c == ')')
            c = ' ';
    vector<string> t;
    istringstream is(line);
    string w;
    while (is >> w)
        t.push_back(w);
    return t;
}

bool loadProgram(const string &path, Tomasulo &sim)
{
    ifstream f(path);
    if (!f)
    {
        cerr << "Erro: nao foi possivel abrir '" << path << "'\n";
        return false;
    }

    string line;
    while (getline(f, line))
    {

        size_t h = line.find('#');
        if (h != string::npos)
            line = line.substr(0, h);

        size_t a = line.find_first_not_of(" \t\r\n");
        if (a == string::npos)
            continue;

        if (line.find('=') != string::npos)
        {
            string lhs = line.substr(0, line.find('='));
            string rhs = line.substr(line.find('=') + 1);

            auto trim = [](string s)
            {
                size_t i = s.find_first_not_of(" \t\r\n");
                size_t j = s.find_last_not_of(" \t\r\n");
                return (i == string::npos) ? string() : s.substr(i, j - i + 1);
            };
            lhs = trim(lhs);
            rhs = trim(rhs);
            double val = atof(rhs.c_str());
            if (lhs.rfind("MEM", 0) == 0 || lhs.rfind("mem", 0) == 0)
            {

                string num;
                for (char c : lhs)
                    if (isdigit(c) || c == '-')
                        num += c;
                long addr = atol(num.c_str());
                sim.mem[addr] = val;
                sim.usedMem.insert(addr);
            }
            else
            {
                sim.touchReg(lhs);
                sim.regVal[lhs] = val;
            }
            continue;
        }

        vector<string> t = tokenize(line);
        if (t.empty())
            continue;
        OpType op = parseOp(t[0]);
        if (op == OP_NONE)
        {
            cerr << "Aviso: operacao desconhecida ignorada: " << line << "\n";
            continue;
        }

        Instruction ins;
        ins.op = op;
        ostringstream txt;

        if (op == OP_LD)
        {

            if (t.size() < 4)
            {
                cerr << "LD malformado: " << line << "\n";
                continue;
            }
            ins.dest = t[1];
            ins.imm = atoi(t[2].c_str());
            ins.base = t[3];
            sim.touchReg(ins.dest);
            sim.touchReg(ins.base);
            txt << "LD " << ins.dest << "," << ins.imm << "(" << ins.base << ")";
        }
        else if (op == OP_SD)
        {

            if (t.size() < 4)
            {
                cerr << "SD malformado: " << line << "\n";
                continue;
            }
            ins.sdata = t[1];
            ins.imm = atoi(t[2].c_str());
            ins.base = t[3];
            sim.touchReg(ins.sdata);
            sim.touchReg(ins.base);
            txt << "SD " << ins.sdata << "," << ins.imm << "(" << ins.base << ")";
        }
        else
        {

            if (t.size() < 4)
            {
                cerr << "Aritmetica malformada: " << line << "\n";
                continue;
            }
            ins.dest = t[1];
            ins.src1 = t[2];
            ins.src2 = t[3];
            sim.touchReg(ins.dest);
            sim.touchReg(ins.src1);
            sim.touchReg(ins.src2);
            txt << opName(op) << " " << ins.dest << "," << ins.src1 << "," << ins.src2;
        }
        ins.text = txt.str();
        sim.prog.push_back(ins);
    }
    return true;
}

int main(int argc, char **argv)
{
    string inputPath = "entrada.txt";
    bool step = false;

    for (int i = 1; i < argc; ++i)
    {
        string a = argv[i];
        if (a == "--step" || a == "-s")
            step = true;
        else
            inputPath = a;
    }

    Tomasulo sim;
    sim.init();
    sim.stepMode = step;

    if (!loadProgram(inputPath, sim))
        return 1;
    if (sim.prog.empty())
    {
        cerr << "Nenhuma instrucao carregada.\n";
        return 1;
    }

    cout << "=========================================================\n";
    cout << " SIMULADOR DO ALGORITMO DE TOMASULO\n";
    cout << " Arquivo de entrada: " << inputPath << "\n";
    cout << " Latencias: LD=" << LAT_LD << " SD=" << LAT_SD
         << " ADD=" << LAT_ADD << " SUB=" << LAT_SUB
         << " MUL=" << LAT_MUL << " DIV=" << LAT_DIV << " (ciclos)\n";
    cout << " Estacoes: Add=" << sim.addRS.size() << " Mult=" << sim.mulRS.size()
         << " Load=" << sim.loadB.size() << " Store=" << sim.storeB.size() << "\n";
    cout << "=========================================================\n";
    cout << "\nPrograma carregado:\n";
    for (size_t i = 0; i < sim.prog.size(); ++i)
        cout << "  " << (i + 1) << ": " << sim.prog[i].text << "\n";

    sim.run();
    return 0;
}
