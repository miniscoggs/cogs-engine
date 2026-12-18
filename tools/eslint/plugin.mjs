// Local ESLint rules for the rules safe subset (src/rules/ and src/bots/): code that must behave the
// same compiled to Lua as it reads in TypeScript. The type-aware ones need typescript-eslint's
// parser with type information.

import typescript from "typescript";

const COLLECTION_TYPES = new Set(["Map", "ReadonlyMap", "Set", "ReadonlySet", "WeakMap", "WeakSet"]);
const COLLECTION_METHODS = new Set(["forEach", "keys", "values", "entries"]);
const FLOORING_FUNCTIONS = new Set(["floor", "trunc"]);

/**
 * Returns the type checker and node map for a rule's file, or throws when it has no types.
 *
 * @param context - The rule context.
 */
function typeServices(context) {
    const services = context.sourceCode.parserServices;
    if (!services?.program) {
        throw new Error(`${context.id} needs type information (parserOptions.projectService)`);
    }
    return services;
}

/**
 * Returns whether a node's type is, or is a union containing, one of the named collections.
 *
 * @param services - The parser services from {@link typeServices}.
 * @param node - The expression to check.
 */
function isCollection(services, node) {
    const type = services.getTypeAtLocation(node);
    const parts = type.isUnion() ? type.types : [type];
    return parts.some((part) => COLLECTION_TYPES.has(part.getSymbol()?.getName() ?? ""));
}

/**
 * Returns whether a node's type is number-like (a number, a numeric literal or an enum of them).
 *
 * @param services - The parser services from {@link typeServices}.
 * @param node - The expression to check.
 */
function isNumeric(services, node) {
    return hasTypeFlag(services, node, typescript.TypeFlags.NumberLike);
}

/**
 * Returns whether a node's type is string-like.
 *
 * @param services - The parser services from {@link typeServices}.
 * @param node - The expression to check.
 */
function isText(services, node) {
    return hasTypeFlag(services, node, typescript.TypeFlags.StringLike);
}

/**
 * Returns whether a node's type, or any member of its union, has one of the given type flags.
 *
 * @param services - The parser services from {@link typeServices}.
 * @param node - The expression to check.
 * @param flags - The typescript.TypeFlags to look for.
 */
function hasTypeFlag(services, node, flags) {
    const type = services.getTypeAtLocation(node);
    const parts = type.isUnion() ? type.types : [type];
    return parts.some((part) => (part.getFlags() & flags) !== 0);
}

const noCollectionIteration = {
    meta: {
        type: "problem",
        docs: { description: "Disallow iterating a Map or Set, whose order differs in Lua" },
        schema: [],
        messages: {
            iterate: "A Map or Set iterates in a different order in Lua: keep the keys in an " +
                "array and loop over that, looking each one up.",
        },
    },
    create(context) {
        const services = typeServices(context);
        const report = (node) => context.report({ node, messageId: "iterate" });
        return {
            ForOfStatement(node) {
                if (isCollection(services, node.right)) {
                    report(node.right);
                }
            },
            SpreadElement(node) {
                if (isCollection(services, node.argument)) {
                    report(node.argument);
                }
            },
            "CallExpression > MemberExpression.callee"(node) {
                const name = node.property.type === "Identifier" ? node.property.name : "";
                if (COLLECTION_METHODS.has(name) && isCollection(services, node.object)) {
                    report(node);
                }
            },
            "CallExpression[callee.object.name='Array'][callee.property.name='from']"(node) {
                const source = node.arguments[0];
                if (source && isCollection(services, source)) {
                    report(source);
                }
            },
        };
    },
};

const noArrayHoles = {
    meta: {
        type: "problem",
        docs: { description: "Disallow array holes, which end a Lua array early" },
        schema: [],
        messages: {
            hole: "An array hole ends the array in Lua (# stops at a gap): give every slot a " +
                "value, eg 0 or an empty string.",
            constructor: "new Array(n) leaves n holes, which end the array in Lua: build the " +
                "array with a loop that pushes each value.",
        },
    },
    create(context) {
        return {
            ArrayExpression(node) {
                if (node.elements.includes(null)) {
                    context.report({ node, messageId: "hole" });
                }
            },
            "NewExpression[callee.name='Array'], CallExpression[callee.name='Array']"(node) {
                context.report({ node, messageId: "constructor" });
            },
        };
    },
};

/**
 * Returns whether a division is the direct argument of Math.floor or Math.trunc.
 *
 * @param node - The division (a BinaryExpression).
 */
function isFloored(node) {
    const parent = node.parent;
    return parent?.type === "CallExpression" &&
        parent.arguments.length === 1 &&
        parent.arguments[0] === node &&
        parent.callee.type === "MemberExpression" &&
        parent.callee.object.type === "Identifier" &&
        parent.callee.object.name === "Math" &&
        parent.callee.property.type === "Identifier" &&
        FLOORING_FUNCTIONS.has(parent.callee.property.name);
}

const noBareDivision = {
    meta: {
        type: "problem",
        docs: { description: "Require / to sit directly inside Math.floor or Math.trunc" },
        schema: [],
        messages: {
            division: "Lua's / always gives a float (6 / 2 is 3.0): wrap the division in " +
                "Math.floor(...) or Math.trunc(...), or multiply instead.",
        },
    },
    create(context) {
        return {
            "BinaryExpression[operator='/']"(node) {
                if (!isFloored(node)) {
                    context.report({ node, messageId: "division" });
                }
            },
            "AssignmentExpression[operator='/=']"(node) {
                context.report({ node, messageId: "division" });
            },
        };
    },
};

const noNumberText = {
    meta: {
        type: "problem",
        docs: { description: "Disallow turning numbers into text implicitly" },
        schema: [],
        messages: {
            text: "Lua writes numbers differently from JavaScript (3 may print as 3.0): keep " +
                "numbers out of text in rules, or format integers with string.format(\"%d\", n).",
        },
    },
    create(context) {
        const services = typeServices(context);
        const report = (node) => context.report({ node, messageId: "text" });
        const checkJoin = (left, right) => {
            if ((isText(services, left) && isNumeric(services, right)) ||
                (isNumeric(services, left) && isText(services, right))) {
                report(isNumeric(services, left) ? left : right);
            }
        };
        return {
            TemplateLiteral(node) {
                if (node.parent?.type === "TaggedTemplateExpression") {
                    return;
                }
                for (const expression of node.expressions) {
                    if (isNumeric(services, expression)) {
                        report(expression);
                    }
                }
            },
            "BinaryExpression[operator='+']"(node) {
                checkJoin(node.left, node.right);
            },
            "AssignmentExpression[operator='+=']"(node) {
                checkJoin(node.left, node.right);
            },
        };
    },
};

const plugin = {
    meta: { name: "cogs-rules" },
    rules: {
        "no-array-holes": noArrayHoles,
        "no-bare-division": noBareDivision,
        "no-collection-iteration": noCollectionIteration,
        "no-number-text": noNumberText,
    },
};

export default plugin;
