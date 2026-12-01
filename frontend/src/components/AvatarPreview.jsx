import { useEffect, useRef } from "react";

// ukuran preview
const PREVIEW_SIZE_PX = 80;

// preview canvas
export default function AvatarPreview({ file }) {
    const canvasRef = useRef(null);

    useEffect(() => {
        let cancelled = false;
        const canvas = canvasRef.current;
        if (!file || !canvas) return undefined;

        createImageBitmap(file)
            .then(bitmap => {
                if (cancelled) return bitmap.close();
                const side = Math.min(bitmap.width, bitmap.height);
                const context = canvas.getContext("2d");
                context.clearRect(0, 0, PREVIEW_SIZE_PX, PREVIEW_SIZE_PX);
                context.drawImage(
                    bitmap,
                    (bitmap.width - side) / 2,
                    (bitmap.height - side) / 2,
                    side,
                    side,
                    0,
                    0,
                    PREVIEW_SIZE_PX,
                    PREVIEW_SIZE_PX,
                );
                return bitmap.close();
            })
            .catch(() => {});

        return () => {
            cancelled = true;
        };
    }, [file]);

    return (
        <canvas
            ref={canvasRef}
            width={PREVIEW_SIZE_PX}
            height={PREVIEW_SIZE_PX}
            aria-label="avatar"
            className="w-full h-full object-cover"
        />
    );
}
