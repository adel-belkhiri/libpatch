BEGIN {
    printf("Binary\tInstructions\tInstruction-success-rate\tFunctions\tFentry-success-rate\n")
    N = 0
}

{
    insns  = $2
    rate   = $3
    funcs  = $4
    fentry = $5

    instructions[N] = insns
    rates[N]        = rate
    functions[N]    = funcs
    fentries[N]     = fentry

    insns_acc  += insns
    insns_acc2 += insns * insns

    rate_acc  += rate
    rate_acc2 += rate * rate

    funcs_acc  += funcs
    fentry_acc += fentry

    rate_wavg   += insns * rate
    fentry_wavg += funcs * fentry

    log_rate   += log(rate)
    log_fentry += log(fentry)

    log_rates[N] = rate
    log_fentries[N] = fentry

    N += 1

    print
}

END {
    rate_avg   = rate_acc / N
    fentry_avg = fentry_acc / N

    for (i=0; i<N; ++i) {
        tmp = rates[i] - rate_avg
        rate_sum += tmp * tmp
    }

    rate_dev = sqrt(rate_sum / N)

    for (i=0; i<N; ++i) {
        tmp = fentries[i] - fentry_avg
        fentry_sum += tmp * tmp
    }

    fentry_dev = sqrt(fentry_sum / N)

    printf("<average>\tN/A\t%f\tN/A\t%f\n", rate_avg, fentry_avg)
    printf("<deviation>\tN/A\t%f\tN/A\t%f\n", rate_dev, fentry_dev)

    rate_wavg   /= insns_acc
    fentry_wavg /= funcs_acc

    for (i=0; i<N; ++i) {
        tmp = rates[i] - rate_wavg
        rate_wsum += instructions[i] * tmp * tmp
    }

    for (i=0; i<N; ++i) {
        tmp = fentries[i] - fentry_wavg
        fentry_wsum += functions[i] * tmp * tmp
    }

    rate_wdev   = sqrt(rate_wsum / ((N - 1) / N * insns_acc))
    fentry_wdev = sqrt(fentry_wsum / ((N - 1) / N * funcs_acc))

    printf("<weighted-average>\tN/A\t%f\tN/A\t%f\n", rate_wavg, fentry_wavg)
    printf("<weighted-deviation>\tN/A\t%f\tN/A\t%f\n", rate_wdev, fentry_wdev)

    rate_gavg   = exp(log_rate / N)
    fentry_gavg = exp(log_fentry / N)

    for (i=0; i<N; ++i) {
        tmp = log(log_rates[i] / rate_gavg)
        log_rate_sum += tmp * tmp
    }

    for (i=0; i<N; ++i) {
        tmp = log(log_fentries[i] / fentry_gavg)
        log_fentry_sum += tmp * tmp
    }

    rate_gdev   = exp(sqrt(log_rate_sum / N))
    fentry_gdev = exp(sqrt(log_fentry_sum / N))

    printf("<geometric-average>\tN/A\t%f\tN/A\t%f\n", rate_gavg, fentry_gavg)
    printf("<geometric-deviation>\tN/A\t%f\tN/A\t%f\n", rate_gdev, fentry_gdev)
}
