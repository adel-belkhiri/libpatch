BEGIN {
    print "\\begin{tabular}{|c|c|c|c|}"
    print "\\hline"
    printf("Package & Success-rate & Instructions & Functions \\\\\n")
    print "\\hline"
}

NR > 1 {
    printf("%s & %f & %f & %f \\\\\n", $1, $2, $3, $5)
}

END {
    print "\\hline"
    print "\\end{tabular}"
}
