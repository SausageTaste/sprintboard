// Delays before each retry of a gallery image that failed to load. A busy
// storage drive (e.g. an encrypted network vault) can fail requests briefly.
export const IMAGE_RETRY_DELAYS_MS = [1000, 3000, 8000];

// The server ignores the query string; it only makes the browser fetch again
// instead of reusing the failed response.
export function retryImageUrl(src: string, attempt: number): string {
    if (attempt <= 0)
        return src;
    return `${src}${src.includes("?") ? "&" : "?"}retry=${attempt}`;
}
