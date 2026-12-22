import { describe, expect, it } from "../testing";
import { defineStrings } from "./strings";

const { t } = defineStrings({ play: "Play", score: "Score {points}", swap: "{first} and {second}, not {first_name}", odd: "100% {word}" });

describe("strings", () => {
    it("look up a text", () => {
        expect(t("play")).toBe("Play");
    });

    it("fill placeholders with words and numbers, a whole number without a point", () => {
        expect(t("score", { points: 6 / 2 })).toBe("Score 3");
        expect(t("score", { points: 2.5 })).toBe("Score 2.5");
        expect(t("swap", { first: "%1", second: "B", first_name: "C" })).toBe("%1 and B, not C");
        expect(t("odd", { word: "x" })).toBe("100% x");
    });

    it("do not compile with a key or a value missing", () => {
        // @ts-expect-error -- no such key
        const unknownKey = (): string => t("quit");
        // @ts-expect-error -- score needs points
        const noValue = (): string => t("score");
        // @ts-expect-error -- and not something else
        const wrongValue = (): string => t("score", { lives: 1 });
        expect([unknownKey, noValue, wrongValue]).toHaveLength(3);
    });
});
