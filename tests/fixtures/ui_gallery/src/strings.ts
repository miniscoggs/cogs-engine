import { defineStrings } from "@cogs/engine/widgets/strings";

const { t } = defineStrings({
    title: "Widget gallery",
    presses: "Pressed {count} times",
    buttons: "Buttons",
    play: "Play",
    unavailable: "Unavailable",
    wide: "As wide as its panel",
    labels: "Labels",
    wrapping:
        "A long label wraps between words wherever it runs out of room, so the same text reads well on a narrow phone and on a wide desktop window.",
    centred: "Centred",
    right: "On the right",
    images: "Images",
    openDialog: "Open dialog",
    dialogTitle: "Leave the workshop?",
    dialogBody: "The cogs stop turning until you come back. Cancel, or a press outside, closes this too.",
    stay: "Stay",
    leave: "Leave",
});

export default t;
