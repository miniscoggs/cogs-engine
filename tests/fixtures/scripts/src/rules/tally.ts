// A fixture for the script build: a class, a generator and a nested throw, in the rules subset.

class Tally {
    private readonly counts: number[] = [];

    add(...values: number[]): void {
        this.counts.push(...values);
    }

    *running(): Generator<number> {
        let total = 0;
        for (const count of this.counts) {
            total += count;
            yield total;
        }
    }

    total(): number {
        let last = 0;
        for (const total of this.running()) {
            last = total;
        }
        return last;
    }
}

function requirePositive(value: number): number {
    if (value <= 0) {
        throw new Error("a tally needs positive values");
    }
    return value;
}

function checkAll(values: number[]): number[] {
    const checked = values.map((value) => requirePositive(value)); // the throw is one call deeper
    return checked;
}

export { Tally, checkAll };
