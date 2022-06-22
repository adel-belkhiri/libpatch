BEGIN {
    printf("Binary\tSuccess-rate\tInstructions\tFunctions\n")
}

{
    rate  = $2
    insns = $3
    funcs = $4

    rate_acc  += rate
    rate_acc2 += rate * rate

    insns_acc  += insns
    insns_acc2 += insns * insns

    funcs_acc  += funcs
    funcs_acc2 += funcs * funcs

    N += 1

    print
}

END {

    rate_avg  = rate_acc / N
    rate_avg2 = rate_acc2 / N
    rate_dev  = sqrt(rate_avg2 - rate_avg * rate_avg)

    insns_avg  = insns_acc / N
    insns_avg2 = insns_acc2 / N
    insns_dev  = sqrt(insns_avg2 - insns_avg * insns_avg)

    funcs_avg  = funcs_acc / N
    funcs_avg2 = funcs_acc2 / N
    funcs_dev  = sqrt(funcs_avg2 - funcs_avg * funcs_avg)

    printf("<average>\t%f\t%f\t%f\n", rate_avg, insns_avg, funcs_avg)
    printf("<deviation>\t%f\t%f\t%f\n", rate_dev, insns_dev, funcs_dev)
}
