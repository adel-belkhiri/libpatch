strtonum("0x" $5) >= 64 && $7 == ".text" && $1 !~ /\.(part|isra|cold|hot|constprop)/ {
    gsub(/ /, "", $1)
    addresses[$2] = $1
    symbols[$1] = $2
}

END {
    for (addr in addresses) {
        sym = addresses[addr]
        if (addr == symbols[sym]) {
            print sym
        }
    }
}
