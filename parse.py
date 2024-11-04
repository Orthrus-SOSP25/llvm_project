import json
import pprint

INST_TYPE = {
    "POP64r": "pushpop",
    "PUSH64r": "pushpop",
    "TAILJMPr64": "branch",
    "TAILJMPm64": "branch",
    "TAILJMPd64": "branch",
    "CALL64pcrel32": "branch",
    "CALL64r": "branch",
    "CALL64m": "branch",
    "JCC_1": "branch",
    "JMP_1": "branch",
    "XOR32rr": "arith",
    "RET64": "arith",
    "SUB64ri8": "arith",
    "CMP64rr": "arith",
    "ADD64rr": "arith",
    "ADD32rr": "arith",
    "XOR64rm": "arith",
    "ADD32ri": "arith",
    "CMP64mr": "arith",
    "TEST32rr": "arith",
    "ADD64rm": "arith",
    "CMP64mi8": "arith",
    "TEST64rr": "arith",
    "CMP32rr": "arith",
    "AND32ri": "arith",
    "LEA64r": "arith",
    "ADD32ri8": "arith",
    "OR64rr": "arith",
    "SHL64ri": "arith",
    "SHL32ri": "arith",
    "CMP32rm": "arith",
    "CMP32ri8": "arith",
    "XOR32rm": "arith",
    "INC32r": "arith",
    "DIV32r": "arith",
    "LEA64_32r": "arith",
    "ADD64ri8": "arith",
    "CMP32mi8": "arith",
    "SETCCr": "arith",
}


def check_profile(result: dict):
    count = {}
    for r in result.values():
        p = r["profile"]
        if p in count:
            count[p] += 1
        else:
            count[p] = 1
    return count


def get_injection(r: dict, itype: str):
    for i in r["injection"]:
        if "FJType." + itype == i["name"].split("|")[-1]:
            return i
    return None


def get_inst_type(n: str, r: dict, info: dict):
    func, pc = n.split("|")
    func = func[3:-1]
    pc = int(pc[3:-1])
    if func not in info:
        print("WARNING:", func)
        return None
    for i in info[func]["insts"]:
        if i["pc"] == pc:
            inst = i["inst"]
            if "=" in inst:
                _, inst = inst.split(" = ")
            tokens = inst.split()
            while tokens[0] in ("frame-setup", "frame-destroy", "nsw", "nuw"):
                tokens = tokens[1:]
            return INST_TYPE[tokens[0]]
    print(func, pc)
    assert False


def skip_fn(name: str):
    WHITE_LIST = {
        "_ZN13PASS_TWO_SCEE7context4exec11scee_commitEPFvPN13PASS_ONE_SCEE5ptr_tINS2_10array_1d_tIcEEEEPNS3_INS2_8writer_tEEEEPFvPNS_5ptr_tINS_10array_1d_tIcEEEEPNSD_INS_8writer_tEEEE"
    }
    for n in WHITE_LIST:
        if n in name:
            return False
    return "PASS_ONE_SCEE" in name


def get_error_type(injection: dict):
    result = injection["result"]
    err = result["data"]["err"]
    if result["error"] != "RunResult.Success":
        return "fail-stop"
    for line in err:
        if "RUN FAILED" in line:
            return "both detected"
        if "CHK FAILED" in line:
            return "orthrus detected"
        if "OUT FAILED" in line:
            return "both detected"
        if "Test failed" in line or "Assertion failed" in line:
            return "undetected"
    return "masked"


def parse(info_path: str, result_path: str):
    with open(info_path, encoding="ascii") as file:
        info: dict = json.load(file)
    with open(result_path, encoding="ascii") as file:
        result: dict = json.load(file)

    print(f"{len(info)} functions")
    inst_count = sum(v["inst_count"] for v in info.values())
    # assert inst_count == len(result)
    print(f"{inst_count} instructions")
    profile_summary = check_profile(result)
    print(f"profile: {profile_summary}")
    print(f"{profile_summary['RunResult.SigTrap']} instructions visited")

    def init_substat():
        return {
            "fail-stop": 0,
            "orthrus detected": 0,
            "both detected": 0,
            "undetected": 0,
            "masked": 0,
        }

    stats = {
        "arith": init_substat(),
        "branch": init_substat(),
        "bitsflip": init_substat(),
    }

    for name, r in result.items():
        if skip_fn(name):
            continue
        if r["profile"] != "RunResult.SigTrap":
            continue
        itype = get_inst_type(name, r, info)
        if itype is None:
            continue
        if itype == "branch":
            inj = get_injection(r, "nop")
            if inj is not None:
                stats["branch"][get_error_type(inj)] += 1
        elif itype == "arith":
            inj = get_injection(r, "nop")
            if inj is not None:
                stats["arith"][get_error_type(inj)] += 1
            inj = get_injection(r, "bitflip")
            if inj is not None:
                stats["bitsflip"][get_error_type(inj)] += 1
            inj = get_injection(r, "stuck_at_0")
            if inj is not None:
                stats["arith"][get_error_type(inj)] += 1
            inj = get_injection(r, "stuck_at_1")
            if inj is not None:
                stats["arith"][get_error_type(inj)] += 1

        # assert get_injection(r, "bitflip") is not None

        # 检测到：chk.cc报错

    pprint.pprint(stats)

    # branching = arith + bitflip
    # branching = jump + nop
    # branching =


# parse("func_fj_infos.json", "hashmap-scee_pass_two.json")
parse("1.json", "2.json")
