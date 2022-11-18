$16 ~ /fit/ {
    fit   += 1
    total += 1
}

$16 ~ /punning/ {
    punning += 1
    total   += 1
}

$16 ~ /alias/ {
    alias += 1
    total += 1
}

$16 ~ /nop/ {
    nop   += 1
    total += 1
}

END {
    printf("Algorithm\tAmount\tProportion\n")
    printf("fit\t%d\t%f\n", fit, fit / total)
    printf("punning\t%d\t%f\n", punning, punning / total)
    printf("alias\t%d\t%f\n", alias, alias / total)
    printf("nop\t%d\t%f\n", nop, nop / total)
    printf("total\t%d\t%f\n", total, total / total)
}
