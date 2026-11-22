import React from "react";
import { IMAGE_RETRY_DELAYS_MS, retryImageUrl } from "../func/imageRetry";

type RetryingImageProps = Omit<React.ImgHTMLAttributes<HTMLImageElement>, "src" | "onError"> & {
    src: string;
};

// An <img> that retries a failed load a few times before showing it as broken.
export default function RetryingImage({ src, ...props }: RetryingImageProps) {
    const [attempt, setAttempt] = React.useState({ src, count: 0 });
    // A new source starts over, including when a virtualized row is reused.
    const count = attempt.src === src ? attempt.count : 0;
    const timer = React.useRef<number | undefined>(undefined);

    React.useEffect(() => () => window.clearTimeout(timer.current), [src]);

    function handleError() {
        const delay = IMAGE_RETRY_DELAYS_MS[count];
        if (delay === undefined)
            return;
        window.clearTimeout(timer.current);
        timer.current = window.setTimeout(() => setAttempt({ src, count: count + 1 }), delay);
    }

    return <img {...props} src={retryImageUrl(src, count)} onError={handleError} />;
}
