import bt2
import operator
import sys

path = sys.argv[1]

none    = 0
fit     = 0
punning = 0
alias   = 0
nop     = 0
nop_fit = 0
total   = 0

nones = dict()

for msg in bt2.TraceCollectionMessageIterator(path):

    if type(msg) is not bt2._EventMessageConst:
        continue

    name = msg.event.name

    algo = msg.event["algorithm"]

    if algo == "none":
        sizes = tuple(list(msg.event["sizes"]))
        if sizes in nones:
            nones[sizes] += 1
        else:
            nones[sizes] = 1
        none += 1
    elif algo == "fit":
        fit += 1
    elif algo == "punning":
        punning += 1
    elif algo == "nop":
        nop += 1
    elif algo == "nop-fit":
        nop_fit += 1
    elif algo == "alias":
        alias += 1
    else:
        print(f"ERROR - Bad algorithm in trace: {algo}")
        exit(1)

    total += 1

print("Algorithm Amount Proportion")
print("fit %d %.3f" % (fit, fit / total))
print("nop %d %.3f" % (nop, nop / total))
print("nop-fit %d %.3f" % (nop_fit, nop_fit / total))
print("alias %d %.3f" % (alias, alias / total))
print("punning %d %.3f" % (punning, punning / total))
print("none %d %.3f" % (none, none / total))
print("total %d %.3f" % (total, total / total))

print("")

print("Patch-window Proportion")
for k, v in sorted(nones.items(), reverse=True, key=operator.itemgetter(1)):
    print("%s %.6f" % (k, v / none))
