// Posts one frame of a WebGPU page to /picture as a PNG, the Nth when the page is opened with
// ?picture=N. web_smoke.py adds it to the demo's page, ahead of the page's own scripts. It copies the
// canvas's texture, as headless Chromium on SwiftShader gives a blank for a screenshot, toBlob or drawImage.
(function () {
    var framesLeft = Number(new URLSearchParams(location.search).get("picture"));
    if (!framesLeft) {
        return;
    }
    var canvasContext = null;
    var configuration = null;

    var configure = GPUCanvasContext.prototype.configure;
    GPUCanvasContext.prototype.configure = function (options) {
        canvasContext = this;
        var usage = options.usage || GPUTextureUsage.RENDER_ATTACHMENT;
        configuration = Object.assign({}, options, { usage: usage | GPUTextureUsage.COPY_SRC });
        return configure.call(this, configuration);
    };

    async function postPicture() {
        var texture = canvasContext.getCurrentTexture(); // the one just drawn, until the frame ends
        var width = texture.width;
        var height = texture.height;
        var bytesPerRow = Math.ceil(width * 4 / 256) * 256; // WebGPU's row alignment
        var buffer = configuration.device.createBuffer({
            size: bytesPerRow * height,
            usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ
        });
        var encoder = configuration.device.createCommandEncoder();
        encoder.copyTextureToBuffer({ texture: texture }, { buffer: buffer, bytesPerRow: bytesPerRow },
            [width, height]);
        configuration.device.queue.submit([encoder.finish()]);
        await buffer.mapAsync(GPUMapMode.READ);

        var source = new Uint8Array(buffer.getMappedRange());
        var image = new ImageData(width, height);
        var isBgra = configuration.format.startsWith("bgra");
        for (var row = 0; row < height; row += 1) {
            for (var column = 0; column < width; column += 1) {
                var from = row * bytesPerRow + column * 4;
                var to = (row * width + column) * 4;
                image.data[to] = source[from + (isBgra ? 2 : 0)];
                image.data[to + 1] = source[from + 1];
                image.data[to + 2] = source[from + (isBgra ? 0 : 2)];
                image.data[to + 3] = 255; // the page shows the canvas opaque
            }
        }
        var copy = new OffscreenCanvas(width, height);
        copy.getContext("2d").putImageData(image, 0, 0);
        await fetch("/picture", { method: "POST", body: await copy.convertToBlob() });
    }

    var requestFrame = window.requestAnimationFrame.bind(window);
    window.requestAnimationFrame = function (draw) {
        return requestFrame(function (time) {
            draw(time);
            framesLeft -= 1;
            if (framesLeft === 0) {
                postPicture();
            }
        });
    };
})();
