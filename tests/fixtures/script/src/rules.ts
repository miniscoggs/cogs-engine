export function score(points: number[]): number {
    let total = 0;
    for (const point of points) {
        total += point;
    }
    return total;
}

export function checkMove(steps: number): number {
    if (steps < 0) {
        throw new Error(`steps must not be negative, got ${steps}`);
    }
    return steps * 2;
}
