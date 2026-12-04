"""talk_text.py — how talk reads a text (MESURES §410-411), the same rules as TalkModule.h: a run of digits is a
NUMBER (110 → one hundred ten) up to 9 999, spelled digit by digit beyond, or when it starts with a 0 (04 → zero
four), or when it touches a letter (c7 → see seven); letters are spelled; . : - are dot, colon, dash; anything
else is a pause (" "). The words of ONE number after its first are said JOINED ("+hundred", "+ninety"): a short
breath between them, not the stop between two items."""
ONES = ["zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve",
        "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"]
TENS = ["twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"]
SIGNS = ("dot", "colon", "dash")

# The silences, in 8 kHz samples — TalkModule.h has the same.
JOIN, WORD, BEFORE_SIGN, AFTER_SIGN, PAUSE = 240, 1200, 1600, 2800, 2400


def number(n):
    if n < 20:
        return [ONES[n]]
    if n < 100:
        return [TENS[n // 10 - 2]] + ([ONES[n % 10]] if n % 10 else [])
    if n < 1000:
        return [ONES[n // 100], "hundred"] + (number(n % 100) if n % 100 else [])
    return number(n // 1000) + ["thousand"] + (number(n % 1000) if n % 1000 else [])


def tokens(text):
    out, i, t = [], 0, text.lower()
    while i < len(t):
        c = t[i]
        if c.isdigit():
            j = i
            while j < len(t) and t[j].isdigit():
                j += 1
            run = t[i:j]
            touches = (i > 0 and t[i - 1].isalpha()) or (j < len(t) and t[j].isalpha())
            if touches or (len(run) > 1 and run[0] == "0") or len(run) > 4:
                out += [ONES[int(d)] for d in run]
            else:
                w = number(int(run))
                out += [w[0]] + ["+" + x for x in w[1:]]
            i = j
            continue
        if "a" <= c <= "z":
            out.append(c)
        elif c in ".:-":
            out.append({".": "dot", ":": "colon", "-": "dash"}[c])
        elif not out or out[-1] != " ":
            out.append(" ")
        i += 1
    return out


def gap_after(cur, nxt):
    """The silence after the word `cur`, before the token `nxt` (None: the end)."""
    if nxt is None:
        return 0
    if cur in SIGNS:
        return AFTER_SIGN
    if nxt.startswith("+"):
        return JOIN
    if nxt in SIGNS:
        return BEFORE_SIGN
    return WORD
