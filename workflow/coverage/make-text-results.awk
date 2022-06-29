BEGIN {
    printf("Binary\tInstructions\tInstruction-success-rate\tFunctions\tFentry-success-rate\n")
}

{
    insns  = $2
    rate   = $3
    funcs  = $4
    fentry = $5

    insns_acc  += insns
    insns_acc2 += insns * insns

    rate_acc  += rate
    rate_acc2 += rate * rate

    funcs_acc  += funcs
    funcs_acc2 += funcs * funcs

    fentry_acc  += fentry
    fentry_acc2 += fentry * fentry

    N += 1

    print
}

END {

    insns_avg  = insns_acc / N
    insns_avg2 = insns_acc2 / N
    insns_dev  = sqrt(insns_avg2 - insns_avg * insns_avg)

    rate_avg  = rate_acc / N
    rate_avg2 = rate_acc2 / N
    rate_dev  = sqrt(rate_avg2 - rate_avg * rate_avg)

    funcs_avg  = funcs_acc / N
    funcs_avg2 = funcs_acc2 / N
    funcs_dev  = sqrt(funcs_avg2 - funcs_avg * funcs_avg)

    fentry_avg  = fentry_acc / N
    fentry_avg2 = fentry_acc2 / N
    fentry_dev  = sqrt(fentry_avg2 - fentry_avg * fentry_avg)

    printf("<average>\t%f\t%f\t%f\t%f\n", insns_avg, rate_avg, funcs_avg, fentry_avg)
    printf("<deviation>\t%f\t%f\t%f\t%f\n", insns_dev, rate_dev, funcs_dev, fentry_dev)
}
