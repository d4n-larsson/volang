words = ["alpha", "beta42", "gamma", "x", "delta7", "epsilon,", "zeta.", "eta;"]
parts = []
seed = 7
for i in range(30000):
    seed = (seed * 1103515245 + 12345) % 2147483648
    parts.append(words[seed % 8])
    parts.append("\n" if seed % 13 == 0 else " ")
text = "".join(parts)
check = 0
for rnd in range(60):
    word_count = digits = lines = 0
    in_word = False
    for c in text:
        if c == "\n":
            lines += 1
            in_word = False
        elif c in " ,.;":
            in_word = False
        else:
            if "0" <= c <= "9":
                digits += 1
            if not in_word:
                word_count += 1
                in_word = True
    check = (check + word_count * 3 + digits * 5 + lines + rnd) % 1000000007
print(len(text), check)
