import React from "react";
import { useNavigate, useParams, useLocation, useSearchParams } from "react-router-dom";
import { VirtuosoGrid } from "react-virtuoso";
import PhotoSwipeLightbox, { type PhotoSwipe } from "photoswipe/lightbox";
import "photoswipe/style.css";

import { watchInitialIndexStatus, type InitialIndexState } from "../func/indexStatus";
import { watchGalleryUpdates } from "../func/galleryPolling";

import Breadcrumbs from "../widgets/Breadcrumbs";
import FolderCard from "../widgets/FolderCard";
import RetryingImage from "../widgets/RetryingImage";
import { downloadImage } from "../func/downloadImage";
import {
    type ImageSortOrder,
    type ViewerSettings,
} from "../func/ViewerSetings";


type ImageFileInfo = {
    src: string;
    name: string;
    thumb?: string;
    w?: number;
    h?: number;
    sortTimeMs?: number | null;
};

type FolderInfo = {
    name: string;
    path: string;
    sortTimeMs?: number | null;
};

interface ImageListResponse {
    indexGeneration: number;
    unscannedFolderCount: number;
    folders: FolderInfo[];
    imageFiles: ImageFileInfo[];
    totalImageCount: number;
    hasMore: boolean;
    nextOffset: number | null;
    nextCursor: string | null;
    thumbnailWidth: number;
    thumbnailHeight: number;
};

const PAGE_SIZE = 100;
const LIGHTBOX_PREFETCH_THRESHOLD = 10;
const MIN_THUMBNAIL_SIZE = 50;
const IMAGE_SORT_OPTIONS: ReadonlyArray<{ value: ImageSortOrder; label: string }> = [
    { value: "date-desc", label: "Newest" },
    { value: "date-asc", label: "Oldest" },
    { value: "name-asc", label: "Name A–Z" },
    { value: "name-desc", label: "Name Z–A" },
];
const IMAGE_DATETIME_FORMATTER = new Intl.DateTimeFormat(undefined, {
    dateStyle: "medium",
    timeStyle: "short",
});

type FormattedDateTime = {
    display: string;
    iso: string;
};

function formatImageDateTime(sortTimeMs: number | null | undefined): FormattedDateTime | null {
    if (sortTimeMs === null || sortTimeMs === undefined)
        return null;

    const date = new Date(sortTimeMs);
    if (Number.isNaN(date.getTime()))
        return null;

    return {
        display: IMAGE_DATETIME_FORMATTER.format(date),
        iso: date.toISOString(),
    };
}

type SafeAreaInsets = {
    top: number;
    right: number;
    bottom: number;
    left: number;
};

type ImageDimensions = {
    width: number;
    height: number;
};

const NO_SAFE_AREA_INSETS: SafeAreaInsets = { top: 0, right: 0, bottom: 0, left: 0 };

type ViewerPoint = { x: number; y: number };

type ViewerZoomLevels = {
    elementSize: ViewerPoint | null;
    panAreaSize: ViewerPoint | null;
    fit: number;
    fill: number;
};

// PhotoSwipe's built-in "fit" and "fill" levels never exceed 1, so images
// smaller than the viewport (common on desktop displays) stay at native
// size. Scale them up to the viewport as well.
function viewportZoomRatios(zoomLevel: ViewerZoomLevels): ViewerPoint | null {
    const { elementSize, panAreaSize } = zoomLevel;
    if (!elementSize || !panAreaSize || !elementSize.x || !elementSize.y)
        return null;

    return { x: panAreaSize.x / elementSize.x, y: panAreaSize.y / elementSize.y };
}

function fitZoomLevel(zoomLevel: ViewerZoomLevels): number {
    const ratios = viewportZoomRatios(zoomLevel);
    return ratios ? Math.min(ratios.x, ratios.y) : zoomLevel.fit;
}

function fillZoomLevel(zoomLevel: ViewerZoomLevels): number {
    const ratios = viewportZoomRatios(zoomLevel);
    return ratios ? Math.max(ratios.x, ratios.y) : zoomLevel.fill;
}

function toLightboxSlides(
    items: ImageFileInfo[],
    naturalDimensions: ReadonlyMap<string, ImageDimensions>,
) {
    return items.map((it) => {
        const dimensions = naturalDimensions.get(it.src);
        return {
            src: it.src,
            w: dimensions?.width ?? it.w ?? 512,
            h: dimensions?.height ?? it.h ?? 512,
            msrc: it.thumb ?? it.src,
        };
    });
}

// Letter for a keyboard shortcut, lowercased. Prefers the typed character so
// the shortcut follows the key's label on Latin layouts such as AZERTY or
// Dvorak. Falls back to the physical key when an input source produces a
// non-Latin character (e.g. Korean "ㅇ" for D).
function shortcutLetter(e: KeyboardEvent): string | null {
    if (/^[a-z]$/i.test(e.key))
        return e.key.toLowerCase();

    const match = /^Key([A-Z])$/.exec(e.code);
    return match ? match[1].toLowerCase() : null;
}

function usesIPhoneDocumentViewportWorkaround(): boolean {
    return /iPhone/i.test(window.navigator.userAgent)
        && window.matchMedia("(display-mode: browser)").matches;
}

// Share of the minimized-chrome inset (screen height minus 100lvh) that sits
// above the layout viewport. The status area above the viewport is constant
// (measured 63.4pt of a 120pt minimized inset on iOS 26 Safari); only the
// bottom bar grows when expanded, so the share must be applied to the
// minimized inset, never to the current innerHeight.
const IPHONE_TOP_CHROME_SHARE = 0.53;

// Logical CSS screen sizes of iPhones able to run iOS 17+ (whose Safari can
// spoof `window.screen`), keyed by the side that stays real: the layout
// width. Lets the real screen height be recovered when the reported one is
// fake. 375 is ambiguous (SE 667 vs X-class 812) and resolved by pixel
// density; 736 (Plus models) only appears in the landscape map because those
// devices cannot run iOS 17 and never spoof.
function iPhoneScreenLongSideForShortSide(shortSide: number): number | null {
    switch (shortSide) {
        case 320: return 568;
        case 375: return window.devicePixelRatio >= 3 ? 812 : 667;
        case 390: return 844;
        case 393: return 852;
        case 402: return 874;
        case 414: return 896;
        case 428: return 926;
        case 430: return 932;
        case 440: return 956;
        default: return null;
    }
}

function iPhoneScreenShortSideForLongSide(longSide: number): number | null {
    switch (longSide) {
        case 568: return 320;
        case 667: return 375;
        case 736: return 414;
        case 812: return 375;
        case 844: return 390;
        case 852: return 393;
        case 874: return 402;
        case 896: return 414;
        case 926: return 428;
        case 932: return 430;
        case 956: return 440;
        default: return null;
    }
}

function measureCssHeight(height: string): number {
    const probe = document.createElement("div");
    Object.assign(probe.style, {
        position: "fixed",
        top: "0",
        left: "0",
        width: "0",
        height,
        visibility: "hidden",
        pointerEvents: "none",
    });
    document.documentElement.appendChild(probe);
    const measured = probe.getBoundingClientRect().height;
    probe.remove();
    return measured;
}

function probeDeviceDimension(dimension: "width" | "height"): number {
    if (!window.matchMedia(`(min-device-${dimension}: 1px)`).matches)
        return Number.NaN;

    let low = 1;
    let high = 4000;
    while (high - low > 1) {
        const mid = Math.floor((low + high) / 2);
        if (window.matchMedia(`(min-device-${dimension}: ${mid}px)`).matches)
            low = mid;
        else
            high = mid;
    }
    return low;
}

let cachedDeviceScreenSize: { shortSide: number; longSide: number } | null | undefined;

function getDeviceScreenSizeFromMediaQueries() {
    if (cachedDeviceScreenSize === undefined) {
        const width = probeDeviceDimension("width");
        const height = probeDeviceDimension("height");
        cachedDeviceScreenSize = Number.isFinite(width) && Number.isFinite(height)
            ? { shortSide: Math.min(width, height), longSide: Math.max(width, height) }
            : null;
    }
    return cachedDeviceScreenSize;
}

function getIPhoneScreenViewport() {
    const isPortrait = window.innerHeight >= window.innerWidth;
    const screenLongSide = Math.max(window.screen.width, window.screen.height);
    const screenShortSide = Math.min(window.screen.width, window.screen.height);
    const device = getDeviceScreenSizeFromMediaQueries();

    // The layout width always reflects real screen points (CSS pixels map
    // 1:1 onto them), so it anchors everything else.
    const width = window.innerWidth;

    // Safari spoofs `window.screen` and the device media queries while
    // fingerprinting protection is active (always in private browsing) —
    // e.g. it reports 414x896 on a 402x874 iPhone 16 Pro. Screen metrics
    // that contradict the real layout width are fake. Recovery order:
    // consistent window.screen → device media queries that disagree with a
    // fake window.screen → the iPhone logical-size catalog above → aspect
    // ratio estimate (within a few points, since recent iPhones share
    // nearly the same aspect ratio).
    let height: number | null;
    if ((isPortrait ? screenShortSide : screenLongSide) === width)
        height = isPortrait ? screenLongSide : screenShortSide;
    else if (device && (device.longSide !== screenLongSide || device.shortSide !== screenShortSide))
        height = isPortrait ? device.longSide : device.shortSide;
    else
        height = isPortrait
            ? iPhoneScreenLongSideForShortSide(width)
            : iPhoneScreenShortSideForLongSide(width);

    if (height === null) {
        const aspectRatio = screenLongSide / screenShortSide;
        height = isPortrait ? width * aspectRatio : width / aspectRatio;
    }

    // Anchor the top inset to the large viewport (chrome minimized) so the
    // overlay keeps the same screen position while Safari's bottom bar
    // expands and collapses.
    const largeViewportHeight = Math.max(window.innerHeight, measureCssHeight("100lvh"));
    const topInset = Math.max(0, (height - largeViewportHeight) * IPHONE_TOP_CHROME_SHARE);

    return { width, height, topInset };
}

function positionEdgeToEdgeOverlay(element: HTMLElement): void {
    if (!usesIPhoneDocumentViewportWorkaround()
        || !element.classList.contains("pswp--edge-to-edge")) {
        return;
    }

    const viewport = getIPhoneScreenViewport();

    element.classList.add("pswp--document-viewport");
    // Home-screen mode also lands here (without a manifest it still matches
    // display-mode: browser) with a correct topInset of 0 — but there the
    // status bar overlays the screen top, so the controls must clear the
    // device safe-area inset instead of the browser chrome estimate.
    element.style.setProperty(
        "--viewer-control-top-inset",
        `max(${viewport.topInset}px, env(safe-area-inset-top, 0px))`,
    );
    element.style.top = `${window.scrollY - viewport.topInset}px`;
    element.style.left = `${window.scrollX}px`;
    element.style.width = `${viewport.width}px`;
    element.style.height = `${viewport.height}px`;
}

function formatDebugNumber(value: number): string {
    return Number.isFinite(value) ? value.toFixed(1) : "?";
}

function formatDebugRect(element: Element | null | undefined): string {
    if (!element)
        return "missing";

    const rect = element.getBoundingClientRect();
    return `${formatDebugNumber(rect.x)},${formatDebugNumber(rect.y)} ${formatDebugNumber(rect.width)}x${formatDebugNumber(rect.height)}`;
}

function startViewerGeometryDiagnostics(pswp: PhotoSwipe): () => void {
    const root = pswp.element;
    if (!root)
        return () => { };

    const debugPanel = document.createElement("pre");
    debugPanel.setAttribute("aria-hidden", "true");
    Object.assign(debugPanel.style, {
        position: "fixed",
        top: "96px",
        left: "4px",
        zIndex: "2147483647",
        maxWidth: "calc(100vw - 8px)",
        maxHeight: "52vh",
        margin: "0",
        padding: "6px",
        overflow: "hidden",
        border: "1px solid rgba(255,255,255,0.8)",
        borderRadius: "4px",
        background: "rgba(0,0,0,0.78)",
        color: "white",
        font: "9px/1.25 ui-monospace, SFMono-Regular, Menlo, monospace",
        whiteSpace: "pre",
        pointerEvents: "none",
        userSelect: "none",
    });
    document.body.appendChild(debugPanel);

    type SavedOutline = { outline: string; outlineOffset: string };
    const outlinedElements = new Map<HTMLElement, SavedOutline>();
    let currentImageElement: HTMLElement | null = null;

    const setOutline = (element: HTMLElement | null | undefined, color: string) => {
        if (!element)
            return;
        if (!outlinedElements.has(element)) {
            outlinedElements.set(element, {
                outline: element.style.outline,
                outlineOffset: element.style.outlineOffset,
            });
        }
        element.style.outline = `2px solid ${color}`;
        element.style.outlineOffset = "-2px";
    };

    const restoreOutline = (element: HTMLElement | null) => {
        if (!element)
            return;
        const saved = outlinedElements.get(element);
        if (!saved)
            return;
        element.style.outline = saved.outline;
        element.style.outlineOffset = saved.outlineOffset;
        outlinedElements.delete(element);
    };

    setOutline(root, "#ff2bd6");
    setOutline(pswp.scrollWrap, "#00e5ff");

    // Ruler ticks labelled in layout-viewport coordinates. A device
    // screenshot then reveals exactly where the layout viewport sits on the
    // physical screen and whether CSS pixels map 1:1 onto screen points.
    const ruler = document.createElement("div");
    ruler.setAttribute("aria-hidden", "true");
    Object.assign(ruler.style, {
        position: "absolute",
        inset: "0",
        zIndex: "2147483646",
        pointerEvents: "none",
        userSelect: "none",
        font: "8px/1 ui-monospace, SFMono-Regular, Menlo, monospace",
    });
    root.appendChild(ruler);

    let rulerOrigin = { x: NaN, y: NaN };

    const addRulerElement = (left: number, top: number, style: Partial<CSSStyleDeclaration>, text?: string) => {
        const el = document.createElement(text === undefined ? "div" : "span");
        if (text !== undefined)
            el.textContent = text;
        Object.assign(el.style, {
            position: "absolute",
            left: `${left}px`,
            top: `${top}px`,
            background: "#00ff6a",
            ...style,
        });
        ruler.appendChild(el);
    };

    const rebuildRuler = (rootRect: DOMRect) => {
        rulerOrigin = { x: rootRect.x, y: rootRect.y };
        ruler.replaceChildren();

        const labelStyle: Partial<CSSStyleDeclaration> = {
            padding: "1px 2px",
            background: "rgba(0,0,0,0.7)",
            color: "#00ff6a",
        };

        for (let viewportY = -300; viewportY <= 1500; viewportY += 50) {
            const localY = viewportY - rootRect.y;
            if (localY < 0 || localY > rootRect.height)
                continue;
            addRulerElement(0, localY, { width: "40px", height: "1px" });
            addRulerElement(44, localY - 4, labelStyle, `y${viewportY}`);
        }

        const xRulerLocalY = 620 - rootRect.y;
        for (let viewportX = -100; viewportX <= 600; viewportX += 50) {
            const localX = viewportX - rootRect.x;
            if (localX < 0 || localX > rootRect.width)
                continue;
            addRulerElement(localX, xRulerLocalY, { width: "1px", height: "24px" });
            addRulerElement(localX + 2, xRulerLocalY + 26, labelStyle, `x${viewportX}`);
        }
    };

    let animationFrame = 0;
    let lastUpdate = 0;
    let stopped = false;

    const update = (timestamp: number) => {
        if (stopped)
            return;

        const slide = pswp.currSlide;
        const imageElement = slide?.content.element instanceof HTMLElement
            ? slide.content.element
            : null;
        if (imageElement !== currentImageElement) {
            restoreOutline(currentImageElement);
            currentImageElement = imageElement;
            setOutline(currentImageElement, "#ffe600");
        }

        if (timestamp - lastUpdate >= 150) {
            lastUpdate = timestamp;
            const visualViewport = window.visualViewport;
            const rootStyle = window.getComputedStyle(root);
            const bounds = slide?.bounds;

            const rootRect = root.getBoundingClientRect();
            if (rootRect.x !== rulerOrigin.x || rootRect.y !== rulerOrigin.y)
                rebuildRuler(rootRect);

            const screenAny = window.screen as unknown as Record<string, number | undefined>;

            debugPanel.textContent = [
                "VIEWER GEOMETRY (magenta=root cyan=wrap yellow=image)",
                `screen ${screen.width}x${screen.height} avail ${screen.availWidth}x${screen.availHeight} dpr ${window.devicePixelRatio}`,
                (() => {
                    const device = getDeviceScreenSizeFromMediaQueries();
                    return device
                        ? `mq device ${device.shortSide}x${device.longSide}`
                        : "mq device missing";
                })(),
                `outer ${window.outerWidth}x${window.outerHeight}`,
                `screenXY ${formatDebugNumber(window.screenX)},${formatDebugNumber(window.screenY)} availTL ${formatDebugNumber(screenAny.availLeft ?? NaN)},${formatDebugNumber(screenAny.availTop ?? NaN)}`,
                `inner ${window.innerWidth}x${window.innerHeight} client ${document.documentElement.clientWidth}x${document.documentElement.clientHeight}`,
                `lvh ${formatDebugNumber(measureCssHeight("100lvh"))} svh ${formatDebugNumber(measureCssHeight("100svh"))}`,
                `scroll ${formatDebugNumber(window.scrollX)},${formatDebugNumber(window.scrollY)}`,
                visualViewport
                    ? `visual ${formatDebugNumber(visualViewport.width)}x${formatDebugNumber(visualViewport.height)} off ${formatDebugNumber(visualViewport.offsetLeft)},${formatDebugNumber(visualViewport.offsetTop)}`
                    : "visual missing",
                visualViewport
                    ? `vpage ${formatDebugNumber(visualViewport.pageLeft)},${formatDebugNumber(visualViewport.pageTop)} scale ${formatDebugNumber(visualViewport.scale)}`
                    : "",
                `html ${formatDebugRect(document.documentElement)}`,
                `body ${formatDebugRect(document.body)}`,
                `root ${formatDebugRect(root)}`,
                `root css ${rootStyle.position} top ${rootStyle.top} left ${rootStyle.left}`,
                `wrap ${formatDebugRect(pswp.scrollWrap)}`,
                `topbar ${formatDebugRect(pswp.topBar)}`,
                `pswp viewport ${formatDebugNumber(pswp.viewportSize.x)}x${formatDebugNumber(pswp.viewportSize.y)} off ${formatDebugNumber(pswp.offset.x)},${formatDebugNumber(pswp.offset.y)}`,
                `slide ${slide ? `${slide.width}x${slide.height}` : "missing"} panArea ${slide ? `${formatDebugNumber(slide.panAreaSize.x)}x${formatDebugNumber(slide.panAreaSize.y)}` : "missing"}`,
                `image ${formatDebugRect(imageElement)}`,
                imageElement instanceof HTMLImageElement
                    ? `natural ${imageElement.naturalWidth}x${imageElement.naturalHeight}`
                    : "natural missing",
                slide
                    ? `zoom ${formatDebugNumber(slide.currZoomLevel)} init ${formatDebugNumber(slide.zoomLevels.initial)} fit ${formatDebugNumber(slide.zoomLevels.fit)} fill ${formatDebugNumber(slide.zoomLevels.fill)}`
                    : "zoom missing",
                slide
                    ? `pan ${formatDebugNumber(slide.pan.x)},${formatDebugNumber(slide.pan.y)}`
                    : "pan missing",
                bounds
                    ? `boundX ${formatDebugNumber(bounds.min.x)}..${formatDebugNumber(bounds.max.x)} center ${formatDebugNumber(bounds.center.x)}`
                    : "boundX missing",
                bounds
                    ? `boundY ${formatDebugNumber(bounds.min.y)}..${formatDebugNumber(bounds.max.y)} center ${formatDebugNumber(bounds.center.y)}`
                    : "boundY missing",
            ].filter(Boolean).join("\n");
        }

        animationFrame = window.requestAnimationFrame(update);
    };

    animationFrame = window.requestAnimationFrame(update);

    return () => {
        stopped = true;
        window.cancelAnimationFrame(animationFrame);
        restoreOutline(currentImageElement);
        for (const [element, saved] of outlinedElements) {
            element.style.outline = saved.outline;
            element.style.outlineOffset = saved.outlineOffset;
        }
        outlinedElements.clear();
        ruler.remove();
        debugPanel.remove();
    };
}


let lockedPageScroll = { x: 0, y: 0 };

function preventViewerPageScroll(event: TouchEvent) {
    if (document.documentElement.classList.contains("pswp-open-noselect"))
        event.preventDefault();
}

function restoreViewerPageScroll() {
    if (!document.documentElement.classList.contains("pswp-open-noselect"))
        return;

    if (window.scrollX !== lockedPageScroll.x || window.scrollY !== lockedPageScroll.y)
        window.scrollTo(lockedPageScroll.x, lockedPageScroll.y);
}


function lockSelection() {
    lockedPageScroll = { x: window.scrollX, y: window.scrollY };
    document.documentElement.classList.add("pswp-open-noselect");
    document.body.classList.add("pswp-open-noselect");
    document.addEventListener("touchmove", preventViewerPageScroll, { passive: false });
    window.addEventListener("scroll", restoreViewerPageScroll);
    (document.activeElement as HTMLElement | null)?.blur?.();
    window.getSelection?.()?.removeAllRanges?.();
}

function unlockSelection() {
    document.removeEventListener("touchmove", preventViewerPageScroll);
    window.removeEventListener("scroll", restoreViewerPageScroll);
    document.documentElement.classList.remove("pswp-open-noselect");
    document.body.classList.remove("pswp-open-noselect");
    window.scrollTo(lockedPageScroll.x, lockedPageScroll.y);
    window.getSelection?.()?.removeAllRanges?.();
}

async function fetchImageList(
    dir: string,
    query: string,
    cursor: string | null,
    recursive: boolean,
    sortOrder: ImageSortOrder,
    avifOnly: boolean,
    signal?: AbortSignal,
    visit = true,
): Promise<ImageListResponse> {
    const url = new URL("/api/images/list", window.location.origin);
    url.searchParams.set("dir", dir);
    url.searchParams.set("query", query);
    if (cursor)
        url.searchParams.set("cursor", cursor);
    url.searchParams.set("limit", String(PAGE_SIZE));
    url.searchParams.set("recursive", recursive ? "1" : "0");
    if (!visit)
        url.searchParams.set("visit", "0");
    url.searchParams.set("sort", sortOrder);
    if (avifOnly)
        url.searchParams.set("avif_only", "1");

    const res = await fetch(url.toString(), { signal });
    if (!res.ok)
        throw new Error(`HTTP ${res.status}`);

    const data = (await res.json()) as ImageListResponse;
    return {
        ...data,
        folders: data.folders ?? [],
    };
}


type GalleryProps = {
    settings: ViewerSettings;
    onChangeSettings: React.Dispatch<React.SetStateAction<ViewerSettings>>;
};

export default function Gallery({ settings, onChangeSettings }: GalleryProps) {
    const [initialIndexState, setInitialIndexState] = React.useState<InitialIndexState>("pending");
    const [initialIndexProgress, setInitialIndexProgress] = React.useState(0);
    const initialIndexReady = initialIndexState === "ready";
    React.useEffect(() => watchInitialIndexStatus(state => {
        setInitialIndexState(state);
        // Reload each published startup phase once, including after retries.
        setInitialIndexProgress(previous => Math.max(previous,
            state === "ready" ? 2 : state === "recent_ready" ? 1 : 0));
    }), []);

    // Query result of image list
    const [imgItems, setImgItems] = React.useState<ImageFileInfo[]>([]);
    const [folders, setFolders] = React.useState<FolderInfo[]>([]);
    const [totalImgCount, setTotalImgCount] = React.useState<number>(0);
    const [thumbnailWidth, setThumbnailWidth] = React.useState<number>(3);
    const [thumbnailHeight, setThumbnailHeight] = React.useState<number>(4);

    const settingsRef = React.useRef(settings);
    const [lightboxReady, setLightboxReady] = React.useState(false);
    const [searchBoxText, setSearchBoxText] = React.useState(settings.searchText || "");
    const [sortMenuOpen, setSortMenuOpen] = React.useState(false);
    const effectiveThumbnailSize = Math.max(MIN_THUMBNAIL_SIZE, settings.thumbnailSize);
    const isListView = settings.imageViewMode === "list";
    const currentSortLabel = IMAGE_SORT_OPTIONS.find(option => option.value === settings.imageSortOrder)?.label
        ?? "Image order";

    const virtuosoRef = React.useRef<any>(null);
    const lightboxRef = React.useRef<PhotoSwipeLightbox | null>(null);
    const sortMenuRef = React.useRef<HTMLDivElement | null>(null);
    const sortButtonRef = React.useRef<HTMLButtonElement | null>(null);
    const lastIndexRef = React.useRef<number>(0);
    // Most recent slide index and browsing direction in the open viewer, used
    // to pick the neighbor to show after deleting the current image.
    const viewerPrevIndexRef = React.useRef<number | null>(null);
    const viewerDirectionRef = React.useRef<1 | -1>(1);
    const loadingRef = React.useRef(false);
    const imgItemsRef = React.useRef(imgItems);
    const pathnameRef = React.useRef("");
    const nextCursorRef = React.useRef<string | null | undefined>(undefined);
    const requestGenerationRef = React.useRef(0);
    const indexGenerationRef = React.useRef(-1);
    const activeRequestRef = React.useRef<AbortController | null>(null);
    const loadMoreRef = React.useRef<() => Promise<void>>(async () => { });
    const safeAreaProbeRef = React.useRef<HTMLDivElement | null>(null);
    const safeAreaInsetsRef = React.useRef<SafeAreaInsets>(NO_SAFE_AREA_INSETS);
    const naturalDimensionsRef = React.useRef(new Map<string, ImageDimensions>());

    const { "*": path } = useParams();   // catch-all route
    const navigate = useNavigate();
    const location = useLocation();
    const [searchParams] = useSearchParams();
    const curDir = path ?? ""; // "" = root

    React.useLayoutEffect(() => {
        const updateSafeAreaInsets = () => {
            const probe = safeAreaProbeRef.current;
            if (!probe)
                return;

            const style = window.getComputedStyle(probe);
            safeAreaInsetsRef.current = {
                top: Number.parseFloat(style.paddingTop) || 0,
                right: Number.parseFloat(style.paddingRight) || 0,
                bottom: Number.parseFloat(style.paddingBottom) || 0,
                left: Number.parseFloat(style.paddingLeft) || 0,
            };

            const pswp = lightboxRef.current?.pswp;
            if (pswp?.element)
                positionEdgeToEdgeOverlay(pswp.element);
            pswp?.updateSize(true);
        };

        updateSafeAreaInsets();
        window.addEventListener("resize", updateSafeAreaInsets);
        window.visualViewport?.addEventListener("resize", updateSafeAreaInsets);

        return () => {
            window.removeEventListener("resize", updateSafeAreaInsets);
            window.visualViewport?.removeEventListener("resize", updateSafeAreaInsets);
        };
    }, []);

    function openAt(index: number) {
        lastIndexRef.current = index;

        const it = imgItems[index];
        if (!it)
            return;

        setSrcInUrl(it.src, false);
        lockSelection();
        lightboxRef.current?.loadAndOpen(index);
    }

    function openDetailsPage(i: number) {
        const it = imgItemsRef.current[i];
        if (!it)
            return;

        const params = new URLSearchParams();
        params.set("src", it.src);
        params.set("dir", curDir);
        params.set("index", String(i));

        const url = `/imagedetails?${params.toString()}`;
        window.open(url, "_blank", "noopener,noreferrer");
    }

    async function deleteCurrentImage(pswp: PhotoSwipe) {
        const i = pswp.currIndex;
        const it = imgItemsRef.current[i];
        if (!it)
            return;

        if (!window.confirm(`Are you sure you want to delete "${it.name}"? This action cannot be undone.`))
            return;

        const url = new URL("/api/images/delete", window.location.origin);
        url.searchParams.set("path", it.src);
        const res = await fetch(url.toString(), { method: "DELETE" });
        if (!res.ok) {
            const detail = await res.text().catch(() => "");
            alert(`Delete failed: HTTP ${res.status}${detail ? `\n${detail}` : ""}`);
            return;
        }

        activeRequestRef.current?.abort();
        activeRequestRef.current = null;
        loadingRef.current = false;
        setImgItems(prev => prev.filter(x => x.src !== it.src));
        imgItemsRef.current = imgItemsRef.current.filter(x => x.src !== it.src);
        setTotalImgCount(prev => Math.max(0, prev - 1));
        naturalDimensionsRef.current.delete(it.src);

        // The viewer may have closed while the request was in flight.
        if (lightboxRef.current?.pswp !== pswp)
            return;

        const remaining = imgItemsRef.current;
        if (remaining.length === 0) {
            pswp.close();
            return;
        }

        // Show the neighbor in the direction the user was browsing. Moving
        // forward, the next image slides into the deleted slot. If the user
        // moved to another slide meanwhile, stay on that image instead.
        const current = pswp.currIndex;
        let target = current !== i
            ? (current > i ? current - 1 : current)
            : (viewerDirectionRef.current > 0 ? i : i - 1);
        if (target >= remaining.length)
            target = remaining.length - 1;
        if (target < 0)
            target = 0;

        pswp.options.dataSource = toLightboxSlides(remaining, naturalDimensionsRef.current);

        // PhotoSwipe caches slide content by index, and every index from the
        // deleted one onward now refers to a different image.
        const loader = pswp.contentLoader;
        for (const content of [...loader._cachedItems]) {
            if (content.index < i)
                continue;
            loader.removeByIndex(content.index);
            if (!content.isAttached && !content.hasSlide)
                content.destroy();
        }

        if (target !== pswp.currIndex)
            pswp.goTo(target);

        // Rebuild the loaded slides at or after the deleted index; their
        // content shifted. An index past the end clears its stale slide. Each
        // refresh dispatches "change", which syncs the URL to the shown image.
        for (let k = Math.max(i, target - 1); k <= target + 1; k++)
            pswp.refreshSlideContent(k);
    }

    const loadMore = React.useCallback(async () => {
        if (loadingRef.current)
            return;
        const cursor = nextCursorRef.current;
        if (cursor === null || cursor === undefined)
            return;
        if (totalImgCount > 0 && imgItemsRef.current.length >= totalImgCount)
            return;

        const generation = requestGenerationRef.current;
        const controller = new AbortController();
        activeRequestRef.current = controller;
        loadingRef.current = true;
        try {
            const data = await fetchImageList(
                curDir,
                settings.searchText,
                cursor,
                settings.filesRecursive,
                settings.imageSortOrder,
                settings.avifOnly,
                controller.signal,
            );
            if (generation !== requestGenerationRef.current)
                return;

            nextCursorRef.current = data.nextCursor;
            setTotalImgCount(data.totalImageCount);

            setImgItems(prev => {
                const seen = new Set(prev.map(x => x.src));
                const merged = [...prev];
                for (const it of data.imageFiles ?? []) {
                    if (!seen.has(it.src)) {
                        seen.add(it.src);
                        merged.push(it);
                    }
                }
                imgItemsRef.current = merged;
                return merged;
            });
        } catch (err) {
            if (!(err instanceof DOMException && err.name === "AbortError"))
                console.error("Failed to load more images:", err);
        } finally {
            if (activeRequestRef.current === controller) {
                activeRequestRef.current = null;
                loadingRef.current = false;
            }
        }
    }, [
        curDir,
        settings.filesRecursive,
        settings.imageSortOrder,
        settings.searchText,
        settings.avifOnly,
        totalImgCount,
    ]);

    React.useEffect(() => {
        loadMoreRef.current = loadMore;
    }, [loadMore]);

    const setSrcInUrl = React.useCallback((src: string | null, replace: boolean) => {
        const p = new URLSearchParams(searchParams);
        if (src) p.set("src", src);
        else p.delete("src");

        const s = p.toString();

        navigate(
            { pathname: pathnameRef.current, search: s ? `?${s}` : "" },
            { replace }
        );
    }, [navigate, searchParams]);

    /*
    const refreshNewFiles = React.useCallback(async () => {
        if (loadingRef.current) return;

        try {
            // Ask backend for newest first
            const res = await fetch(
                `/api/images/list?dir=${encodeURIComponent(curDir)}&offset=0&limit=50`
            );

            const data = await res.json();

            const incoming: ImageFileInfo[] = data.files ?? [];

            if (!incoming.length) return;

            setItems(prev => {
                const seen = new Set(prev.map(x => x.src));
                const merged = [...prev];

                let added = false;

                for (const it of incoming) {
                    if (!seen.has(it.src)) {
                        merged.unshift(it); // newest on top
                        added = true;
                    }
                }

                return added ? merged : prev;
            });

        } catch (e) {
            console.warn("refresh failed", e);
        }
    }, [curDir]);
    */

    React.useEffect(() => {
        imgItemsRef.current = imgItems;
    }, [imgItems]);

    React.useEffect(() => {
        pathnameRef.current = location.pathname;
    }, [location.pathname]);

    React.useEffect(() => {
        const generation = requestGenerationRef.current + 1;
        requestGenerationRef.current = generation;
        activeRequestRef.current?.abort();

        const controller = new AbortController();
        activeRequestRef.current = controller;
        nextCursorRef.current = undefined;
        setFolders([]);
        setImgItems([]);
        setTotalImgCount(0);
        imgItemsRef.current = [];
        loadingRef.current = true;

        (async () => {
            try {
                let data = await fetchImageList(
                    curDir,
                    settings.searchText,
                    null,
                    settings.filesRecursive,
                    settings.imageSortOrder,
                    settings.avifOnly,
                    controller.signal,
                );
                if (generation !== requestGenerationRef.current)
                    return;

                indexGenerationRef.current = data.indexGeneration;

                const targetSrc = new URLSearchParams(window.location.search).get("src");
                const merged: ImageFileInfo[] = [];
                const seen = new Set<string>();

                const appendPage = (page: ImageListResponse) => {
                    for (const it of page.imageFiles ?? []) {
                        if (!seen.has(it.src)) {
                            seen.add(it.src);
                            merged.push(it);
                        }
                    }
                    nextCursorRef.current = page.nextCursor;
                    imgItemsRef.current = [...merged];
                    setImgItems([...merged]);
                    setTotalImgCount(page.totalImageCount);
                };

                setFolders(data.folders || []);
                setThumbnailWidth(data.thumbnailWidth || 512);
                setThumbnailHeight(data.thumbnailHeight || 512);
                appendPage(data);

                while (
                    targetSrc &&
                    !seen.has(targetSrc) &&
                    data.nextCursor !== null
                ) {
                    data = await fetchImageList(
                        curDir,
                        settings.searchText,
                        data.nextCursor,
                        settings.filesRecursive,
                        settings.imageSortOrder,
                        settings.avifOnly,
                        controller.signal,
                    );
                    if (generation !== requestGenerationRef.current)
                        return;
                    appendPage(data);
                }
            } catch (err) {
                if (!(err instanceof DOMException && err.name === "AbortError"))
                    console.error("Failed to load images:", err);
            } finally {
                if (activeRequestRef.current === controller) {
                    activeRequestRef.current = null;
                    loadingRef.current = false;
                }
            }
        })();

        return () => controller.abort();
    }, [
        initialIndexProgress,
        curDir,
        settings.filesRecursive,
        settings.imageSortOrder,
        settings.searchText,
        settings.avifOnly,
    ]);

    // Update the already-loaded range when background discovery or a visit
    // completes. Periodic visits keep the open folder current even when the
    // index has not changed; their responses never replace loaded pages.
    React.useEffect(() => watchGalleryUpdates({
        isPaused: () => loadingRef.current || Boolean(lightboxRef.current?.pswp) || document.hidden,
        getRequestGeneration: () => requestGenerationRef.current,
        visit: signal => fetchImageList(curDir, settings.searchText, null,
            settings.filesRecursive, settings.imageSortOrder, settings.avifOnly, signal),
        refresh: async ({ signal, isCurrent }) => {
            const status = await fetch("/api/images/index/status", {
                signal, cache: "no-store",
            });
            if (!status.ok)
                return;
            const { generation: indexGeneration } = await status.json() as { generation: number };
            if (!Number.isSafeInteger(indexGeneration) || indexGeneration === indexGenerationRef.current
                || !isCurrent())
                return;

            const previousItems = imgItemsRef.current;
            const desiredCount = Math.max(PAGE_SIZE, previousItems.length);
            const files: ImageFileInfo[] = [];
            const seen = new Set<string>();
            let cursor: string | null = null;
            let page: ImageListResponse;
            do {
                if (!isCurrent())
                    return;
                page = await fetchImageList(curDir, settings.searchText, cursor,
                    settings.filesRecursive, settings.imageSortOrder, settings.avifOnly,
                    signal, false);
                for (const file of page.imageFiles) {
                    if (!seen.has(file.src)) {
                        seen.add(file.src);
                        files.push(file);
                    }
                }
                cursor = page.nextCursor;
            } while (cursor !== null && files.length < desiredCount);

            // Navigation, pagination, deletion, or opening a lightbox may
            // have happened while the replacement pages were in flight.
            if (!isCurrent() || imgItemsRef.current !== previousItems)
                return;
            indexGenerationRef.current = indexGeneration;
            nextCursorRef.current = page.nextCursor;
            imgItemsRef.current = files;
            setImgItems(files);
            setFolders(page.folders);
            setTotalImgCount(page.totalImageCount);
            setThumbnailWidth(page.thumbnailWidth || 512);
            setThumbnailHeight(page.thumbnailHeight || 512);
        },
        onError: error => console.error("Failed to refresh visited folders:", error),
    }), [curDir, settings.searchText, settings.filesRecursive, settings.imageSortOrder, settings.avifOnly]);

    React.useEffect(() => {
        if (!lightboxRef.current) {
            let stopGeometryDiagnostics: (() => void) | null = null;
            // paddingFn, getViewportSizeFn, and mainClass are assigned below
            // from the current settings on every effect run.
            const lb = new PhotoSwipeLightbox({
                pswpModule: () => import("photoswipe"),
                loop: false,
                maxZoomLevel: 4,
                bgOpacity: 1,
            });

            lb.on("firstUpdate", () => {
                const element = lb.pswp?.element;
                if (element)
                    positionEdgeToEdgeOverlay(element);
            });

            lb.on("openingAnimationStart", () => {
                // PhotoSwipe makes its controls visible immediately after this
                // event. Hide them before the browser paints.
                queueMicrotask(() => {
                    lb.pswp?.element?.classList.remove("pswp--ui-visible");
                });
            });

            lb.on("afterInit", () => {
                const pswp = lb.pswp;
                if (!pswp?.element)
                    return;

                const revealControls = () => {
                    pswp.element?.classList.add("pswp--ui-visible");
                };

                // Touch taps use PhotoSwipe's toggle-controls action. Desktop
                // clicks zoom or close, so reveal controls through mouse and
                // keyboard activity without replacing those click actions.
                // iOS/Safari replays touch taps as synthetic mouse events
                // (mousemove included), which would re-reveal controls right
                // after opening on every tap; only real mouse input should count.
                const revealOnRealMouseMove = (e: Event) => {
                    if ((e as PointerEvent).pointerType === "mouse")
                        revealControls();
                };
                pswp.events.add(pswp.element, "pointermove", revealOnRealMouseMove);
                pswp.events.add(pswp.element, "focusin", revealControls);
            });

            lb.on("afterInit", () => {
                const pswp = lb.pswp;
                if (!pswp?.element || !settingsRef.current.viewerDiagnostics)
                    return;

                stopGeometryDiagnostics?.();
                stopGeometryDiagnostics = startViewerGeometryDiagnostics(pswp);
            });

            lb.on("destroy", () => {
                stopGeometryDiagnostics?.();
                stopGeometryDiagnostics = null;
            });

            lb.on("loadComplete", ({ content, slide, isError }) => {
                const image = content.element;
                if (isError || !slide || !(image instanceof HTMLImageElement))
                    return;

                const width = image.naturalWidth;
                const height = image.naturalHeight;
                if (!width || !height)
                    return;

                const src = String(content.data.src ?? "");
                if (src)
                    naturalDimensionsRef.current.set(src, { width, height });

                if (slide.width === width && slide.height === height)
                    return;

                Object.assign(content.data, { w: width, h: height, width, height });
                Object.assign(slide.data, { w: width, h: height, width, height });
                content.width = width;
                content.height = height;
                slide.width = width;
                slide.height = height;

                // PhotoSwipe lays out a slide from the dimensions supplied before
                // the image loads. Recalculate once the browser has decoded the
                // image so zoom, pan bounds, and centering use its real boundary.
                slide.resize();
            });

            lb.on("change", () => {
                const pswp = lb.pswp;
                if (!pswp)
                    return;

                const onKeyDown = async (e: KeyboardEvent) => {
                    if (e.target instanceof HTMLInputElement || e.target instanceof HTMLTextAreaElement) {
                        return;
                    }

                    const letter = shortcutLetter(e);
                    const command = e.ctrlKey || e.metaKey;
                    const plain = !command && !e.altKey;

                    // Mac keyboards label Backspace as "delete" and lack a
                    // forward Delete key.
                    if (e.key === "Delete" || e.key === "Backspace") {
                        e.preventDefault();
                        deleteCurrentImage(pswp);
                    }
                    else if ((plain && letter === "d") || (command && !e.altKey && letter === "s")) {
                        // Also suppresses the browser's save-page dialog on
                        // auto-repeat, without downloading again.
                        e.preventDefault();
                        if (e.repeat)
                            return;
                        const it = imgItemsRef.current[pswp.currIndex];
                        if (it)
                            downloadImage(it.src);
                    }
                    else if (plain && letter === "i") {
                        e.preventDefault();
                        if (!e.repeat)
                            openDetailsPage(pswp.currIndex);
                    }
                };

                pswp.on("afterInit", () => {
                    window.addEventListener("keydown", onKeyDown);
                });

                pswp.on("destroy", () => {
                    window.removeEventListener("keydown", onKeyDown);
                });

                pswp.element?.classList.remove("pswp-menu-open");

                const i = pswp.currIndex;
                lastIndexRef.current = i;

                const prevViewerIndex = viewerPrevIndexRef.current;
                if (prevViewerIndex !== null && i !== prevViewerIndex)
                    viewerDirectionRef.current = i > prevViewerIndex ? 1 : -1;
                viewerPrevIndexRef.current = i;

                if (
                    i >= imgItemsRef.current.length - LIGHTBOX_PREFETCH_THRESHOLD
                ) {
                    void loadMoreRef.current();
                }

                const it = imgItemsRef.current[i];
                if (!it)
                    return;

                setSrcInUrl(it.src, true);
            });

            lb.on("close", () => {
                unlockSelection();
                viewerPrevIndexRef.current = null;
                viewerDirectionRef.current = 1;

                if (location.pathname.startsWith("/images")) {
                    setSrcInUrl(null, true);
                }

                virtuosoRef.current?.scrollToIndex({
                    index: lastIndexRef.current,
                    align: "center",   // center it nicely
                    behavior: "smooth"
                });
            });

            lb.on("uiRegister", () => {
                const pswp = lb.pswp;
                if (!pswp)
                    return;
                if (!pswp.ui)
                    return;

                pswp.ui.registerElement({
                    name: "tap-prev",
                    order: 5,
                    isButton: false,
                    appendTo: "root",
                    html: "",
                    onInit: (el) => {
                        el.classList.add("pswp-tapzone");

                        el.style.position = "absolute";
                        el.style.left = "env(safe-area-inset-left, 0px)";
                        el.style.top = "80%";
                        el.style.bottom = "env(safe-area-inset-bottom, 0px)";
                        el.style.width = "calc((100% - env(safe-area-inset-left, 0px) - env(safe-area-inset-right, 0px)) / 2)";
                        el.style.zIndex = "9999";
                        el.style.touchAction = "manipulation";
                        el.style.pointerEvents = "auto";

                        function flash() {
                            el.classList.add("active");
                            requestAnimationFrame(() => {
                                setTimeout(() => el.classList.remove("active"), 120);
                            });
                        }

                        el.addEventListener("pointerdown", (_) => {
                            flash();
                        });

                        el.addEventListener("click", (e) => {
                            e.preventDefault();
                            e.stopPropagation();
                            pswp.prev();
                        });
                    },
                });

                pswp.ui.registerElement({
                    name: "tap-next",
                    order: 6,
                    isButton: false,
                    appendTo: "root",
                    html: "",
                    onInit: (el) => {
                        el.classList.add("pswp-tapzone");

                        el.style.position = "absolute";
                        el.style.right = "env(safe-area-inset-right, 0px)";
                        el.style.top = "80%";
                        el.style.bottom = "env(safe-area-inset-bottom, 0px)";
                        el.style.width = "calc((100% - env(safe-area-inset-left, 0px) - env(safe-area-inset-right, 0px)) / 2)";
                        el.style.zIndex = "9999";
                        el.style.touchAction = "manipulation";
                        el.style.pointerEvents = "auto";

                        function flash() {
                            el.classList.add("active");
                            requestAnimationFrame(() => {
                                setTimeout(() => el.classList.remove("active"), 120);
                            });
                        }

                        el.addEventListener("pointerdown", (_) => {
                            flash();
                        });

                        el.addEventListener("click", (e) => {
                            e.preventDefault();
                            e.stopPropagation();
                            pswp.next();
                        });
                    },
                });

                pswp.ui.registerElement({
                    name: "menu-btn",
                    order: 7,              // choose position
                    isButton: true,
                    appendTo: "bar",
                    html: "☰",             // start with text icon
                    onClick: () => {
                        // toggle menu
                        const root = pswp.element;               // PhotoSwipe root
                        root?.classList.toggle("pswp-menu-open");
                    },
                });

                pswp.ui.registerElement({
                    name: "menu-panel",
                    order: 9,
                    isButton: false,
                    appendTo: "root",
                    html: `
    <div class="pswp-menu">
      <button class="pswp-menu-item" data-action="details">Details...</button>
      <button class="pswp-menu-item" data-action="download">Download image</button>
      <button class="pswp-menu-item" data-action="newtab">Open in new tab</button>
      <button class="pswp-menu-item" data-action="copy">Copy URL</button>
      <button class="pswp-menu-item" data-action="delete">Delete</button>
    </div>
    <div class="pswp-menu-backdrop"></div>
  `,
                    onInit: (el) => {
                        const root = pswp.element!;

                        const backdrop = el.querySelector(".pswp-menu-backdrop") as HTMLDivElement;
                        backdrop.addEventListener("click", () => root.classList.remove("pswp-menu-open"));

                        el.addEventListener("click", async (e) => {
                            const t = e.target as HTMLElement;
                            const btn = t.closest(".pswp-menu-item") as HTMLElement | null;
                            if (!btn) return;

                            const action = btn.getAttribute("data-action");
                            const i = pswp.currIndex;
                            const it = imgItemsRef.current[i];
                            if (!it)
                                return;

                            if (action === "newtab") {
                                window.open(it.src, "_blank", "noopener,noreferrer");
                            } else if (action === "download") {
                                downloadImage(it.src);
                            } else if (action === "copy") {
                                try { await navigator.clipboard.writeText(it.src); } catch { }
                            } else if (action === "details") {
                                openDetailsPage(pswp.currIndex);
                            }
                            else if (action === "delete") {
                                deleteCurrentImage(pswp);
                            }

                            root.classList.remove("pswp-menu-open");
                        });
                    },
                });
            });

            lb.init();
            lightboxRef.current = lb;
            setLightboxReady(true);
        }

        const lb = lightboxRef.current;
        const lbOptions = lb.options;
        const dataSource = toLightboxSlides(imgItems, naturalDimensionsRef.current);

        lbOptions.initialZoomLevel = settings.fillScreen ? fillZoomLevel : fitZoomLevel;
        lbOptions.secondaryZoomLevel = settings.fillScreen ? fitZoomLevel : fillZoomLevel;
        lbOptions.mainClass = settings.edgeToEdge ? "pswp--edge-to-edge" : "";
        lbOptions.paddingFn = () => settings.edgeToEdge
            ? NO_SAFE_AREA_INSETS
            : safeAreaInsetsRef.current;
        lbOptions.getViewportSizeFn = (_options, pswpBase) => {
            const element = (pswpBase as PhotoSwipe).element;
            if (settings.edgeToEdge && element) {
                return { x: element.clientWidth, y: element.clientHeight };
            }

            return { x: document.documentElement.clientWidth, y: window.innerHeight };
        };
        lbOptions.dataSource = dataSource;

        const pswp = lb.pswp;
        if (pswp) {
            const previousCount = pswp.getNumItems();
            pswp.options.dataSource = dataSource;

            const nextIndex = pswp.currIndex + 1;
            if (dataSource.length > previousCount && nextIndex < dataSource.length)
                pswp.refreshSlideContent(nextIndex);
        }

        return () => {
            // don't destroy on every imgItems change; destroy only on unmount
        };
    }, [imgItems, settings.fillScreen, settings.edgeToEdge]);

    React.useEffect(() => {
        if (!lightboxReady)
            return;

        const lb = lightboxRef.current;
        if (!lb)
            return;

        const src = searchParams.get("src");

        // no src => close
        if (!src) {
            if (lb.pswp)
                lb.pswp.close();
            return;
        }

        // wait until list is loaded enough to find it
        const idx = imgItemsRef.current.findIndex(x => x.src === src);
        if (idx < 0)
            return;

        // already open at correct slide
        if (lb.pswp && lb.pswp.currIndex === idx)
            return;

        lockSelection();
        lb.loadAndOpen(idx);
    }, [lightboxReady, imgItems.length, searchParams, location.key]);

    // destroy on unmount
    React.useEffect(() => {
        return () => {
            activeRequestRef.current?.abort();
            lightboxRef.current?.destroy();
            lightboxRef.current = null;
        };
    }, []);

    /*
    React.useEffect(() => {
        const interval = setInterval(() => {
            refreshNewFiles();
        }, 5000); // every 5s (tune later)

        return () => clearInterval(interval);
    }, [curDir, imgItems.length]);
    */

    React.useEffect(() => {
        settingsRef.current = settings;
    }, [settings]);

    React.useEffect(() => {
        if (!sortMenuOpen)
            return;

        const focusFrame = window.requestAnimationFrame(() => {
            sortMenuRef.current
                ?.querySelector<HTMLButtonElement>(`[data-sort-order="${settings.imageSortOrder}"]`)
                ?.focus();
        });

        const closeOnOutsidePointer = (event: PointerEvent) => {
            if (event.target instanceof Node && !sortMenuRef.current?.contains(event.target))
                setSortMenuOpen(false);
        };

        const closeOnEscape = (event: KeyboardEvent) => {
            if (event.key !== "Escape")
                return;
            event.preventDefault();
            setSortMenuOpen(false);
            sortButtonRef.current?.focus();
        };

        document.addEventListener("pointerdown", closeOnOutsidePointer);
        document.addEventListener("keydown", closeOnEscape);

        return () => {
            window.cancelAnimationFrame(focusFrame);
            document.removeEventListener("pointerdown", closeOnOutsidePointer);
            document.removeEventListener("keydown", closeOnEscape);
        };
    }, [settings.imageSortOrder, sortMenuOpen]);

    const changeImageSortOrder = (imageSortOrder: ImageSortOrder) => {
        onChangeSettings(current => ({ ...current, imageSortOrder }));
    };

    const selectImageSortOrder = (imageSortOrder: ImageSortOrder) => {
        changeImageSortOrder(imageSortOrder);
        setSortMenuOpen(false);
        sortButtonRef.current?.focus();
    };

    const toggleNameSortOrder = () => {
        changeImageSortOrder(settings.imageSortOrder === "name-asc" ? "name-desc" : "name-asc");
    };

    const toggleDateSortOrder = () => {
        changeImageSortOrder(settings.imageSortOrder === "date-desc" ? "date-asc" : "date-desc");
    };

    return (
        <div className="app-page">
            <div ref={safeAreaProbeRef} className="safe-area-probe" aria-hidden="true" />
            <div className="headerRow">
                <h2 style={{ margin: 0 }}>Sprintboard Images</h2>
            </div>

            {!initialIndexReady && (
                <p role="status" aria-live="polite">
                    {initialIndexState === "failed"
                        ? "Library update interrupted. Retrying…"
                        : initialIndexState === "loading_cache"
                            ? "Loading saved image metadata…"
                            : initialIndexState === "recent_ready"
                                ? "Recent folders scanned. Updating the rest of the library…"
                                : imgItems.length > 0 || folders.length > 0
                                    ? "Updating library…"
                                    : "Scanning library…"}
                </p>
            )}

            <div style={{ height: 12 }} />

            <Breadcrumbs dir={curDir} onNavigate={p => navigate(`/images/${p}`)} />

            <div style={{ height: 12 }} />

            <div className="gallery-toolbar">
                <form
                    className="gallery-search-form"
                    onSubmit={(e) => {
                        e.preventDefault();
                        onChangeSettings(prev => ({ ...prev, searchText: searchBoxText }));
                    }}
                >
                    <input
                        className="gallery-search-input"
                        type="search"
                        placeholder="Search..."
                        aria-label="Search images"
                        value={searchBoxText}
                        onChange={(e) => setSearchBoxText(e.target.value)}
                    />
                </form>

                <div className="gallery-toolbar-actions">
                    <div className="gallery-sort" ref={sortMenuRef}>
                        <button
                            ref={sortButtonRef}
                            className="gallery-sort-button"
                            type="button"
                            aria-label={`Sort images. Current order: ${currentSortLabel}`}
                            aria-haspopup="menu"
                            aria-expanded={sortMenuOpen}
                            title={`Sort images: ${currentSortLabel}`}
                            onClick={() => setSortMenuOpen(open => !open)}
                        >
                            <svg viewBox="0 0 24 24" aria-hidden="true">
                                <path d="M4 6h10M4 12h7M4 18h4M18 5v14m-3-3 3 3 3-3" />
                            </svg>
                        </button>

                        {sortMenuOpen && (
                            <div className="gallery-sort-menu" role="menu" aria-label="Image order">
                                {IMAGE_SORT_OPTIONS.map(option => {
                                    const selected = option.value === settings.imageSortOrder;
                                    return (
                                        <button
                                            key={option.value}
                                            className={`gallery-sort-option${selected ? " selected" : ""}`}
                                            type="button"
                                            role="menuitemradio"
                                            aria-checked={selected}
                                            data-sort-order={option.value}
                                            onClick={() => selectImageSortOrder(option.value)}
                                        >
                                            <span>{option.label}</span>
                                            <span className="gallery-sort-check" aria-hidden="true">✓</span>
                                        </button>
                                    );
                                })}
                            </div>
                        )}
                    </div>

                    <div className="gallery-view-toggle" role="group" aria-label="Image view">
                        <button
                            className="gallery-view-button"
                            type="button"
                            aria-label="Grid view"
                            aria-pressed={!isListView}
                            title="Grid view"
                            onClick={() => onChangeSettings(current => ({ ...current, imageViewMode: "grid" }))}
                        >
                            <svg viewBox="0 0 24 24" aria-hidden="true">
                                <rect x="4" y="4" width="6" height="6" rx="1" />
                                <rect x="14" y="4" width="6" height="6" rx="1" />
                                <rect x="4" y="14" width="6" height="6" rx="1" />
                                <rect x="14" y="14" width="6" height="6" rx="1" />
                            </svg>
                        </button>
                        <button
                            className="gallery-view-button"
                            type="button"
                            aria-label="List view"
                            aria-pressed={isListView}
                            title="List view"
                            onClick={() => onChangeSettings(current => ({ ...current, imageViewMode: "list" }))}
                        >
                            <svg viewBox="0 0 24 24" aria-hidden="true">
                                <path d="M9 6h11M9 12h11M9 18h11" />
                                <rect x="4" y="4" width="2.5" height="2.5" rx=".5" />
                                <rect x="4" y="10.75" width="2.5" height="2.5" rx=".5" />
                                <rect x="4" y="17.5" width="2.5" height="2.5" rx=".5" />
                            </svg>
                        </button>
                    </div>
                </div>
            </div>

            <div style={{ height: 12 }} />

            {isListView ? (
                <div className="gallery-list" role="region" aria-label="Images and folders">
                    <div className="gallery-list-header">
                        <div aria-hidden="true" />
                        <div
                            className="gallery-list-column-heading"
                            role="columnheader"
                            aria-sort={settings.imageSortOrder === "name-asc"
                                ? "ascending"
                                : settings.imageSortOrder === "name-desc" ? "descending" : "none"}
                        >
                            <button type="button" onClick={toggleNameSortOrder}>
                                <span>Name</span>
                                <span className="gallery-list-sort-indicator" aria-hidden="true">
                                    {settings.imageSortOrder === "name-asc"
                                        ? "↑"
                                        : settings.imageSortOrder === "name-desc" ? "↓" : ""}
                                </span>
                            </button>
                        </div>
                        <div
                            className="gallery-list-column-heading gallery-list-datetime"
                            role="columnheader"
                            aria-sort={settings.imageSortOrder === "date-asc"
                                ? "ascending"
                                : settings.imageSortOrder === "date-desc" ? "descending" : "none"}
                        >
                            <button type="button" onClick={toggleDateSortOrder}>
                                <span>Datetime</span>
                                <span className="gallery-list-sort-indicator" aria-hidden="true">
                                    {settings.imageSortOrder === "date-asc"
                                        ? "↑"
                                        : settings.imageSortOrder === "date-desc" ? "↓" : ""}
                                </span>
                            </button>
                        </div>
                    </div>

                    <div className="gallery-list-folders">
                        {folders.map(folder => {
                            const dateTime = formatImageDateTime(folder.sortTimeMs);
                            return (
                                <button
                                    key={folder.path}
                                    className="gallery-list-row gallery-list-folder-row"
                                    type="button"
                                    aria-label={`Open folder ${folder.name}${dateTime ? `, ${dateTime.display}` : ""}`}
                                    onClick={() => navigate(`/images/${folder.path}`)}
                                >
                                    <span className="gallery-list-thumbnail" aria-hidden="true">
                                        <span className="gallery-list-folder-icon" />
                                    </span>
                                    <span className="gallery-list-name" title={folder.name}>{folder.name}</span>
                                    <span className="gallery-list-datetime">
                                        {dateTime && <time dateTime={dateTime.iso}>{dateTime.display}</time>}
                                    </span>
                                </button>
                            );
                        })}
                    </div>

                    <VirtuosoGrid
                        ref={virtuosoRef}
                        useWindowScroll
                        key={`${curDir}:list`}
                        style={{ height: "100%" }}
                        data={imgItems}
                        endReached={loadMore}
                        overscan={600}
                        listClassName="gallery-list-images"
                        itemContent={(index, it) => {
                            const dateTime = formatImageDateTime(it.sortTimeMs);
                            return (
                                <button
                                    className="gallery-list-row gallery-list-image-row"
                                    type="button"
                                    aria-label={`Open image ${it.name}${dateTime ? `, ${dateTime.display}` : ""}`}
                                    onClick={() => openAt(index)}
                                >
                                    <span className="gallery-list-thumbnail">
                                        <RetryingImage
                                            src={it.thumb || it.src}
                                            alt=""
                                            loading="lazy"
                                            decoding="auto"
                                        />
                                    </span>
                                    <span className="gallery-list-name" title={it.name}>{it.name}</span>
                                    <span className="gallery-list-datetime">
                                        {dateTime && <time dateTime={dateTime.iso}>{dateTime.display}</time>}
                                    </span>
                                </button>
                            );
                        }}
                    />
                </div>
            ) : (
                <>
                    <div
                        style={{
                            display: "grid",
                            gridTemplateColumns: `repeat(auto-fill, minmax(${effectiveThumbnailSize}px, 1fr))`,
                            gap: 12,
                        }}
                    >
                        {folders.map((d) => (
                            <FolderCard key={d.path} name={d.name} onClick={() => navigate(`/images/${d.path}`)} />
                        ))}
                    </div>

                    <div style={{ height: 12 }} />

                    <VirtuosoGrid
                        ref={virtuosoRef}
                        useWindowScroll
                        key={`${curDir}:grid`}
                        style={{ height: "100%" }}
                        data={imgItems}
                        endReached={loadMore}
                        overscan={600}
                        listClassName="grid"
                        itemContent={(index, it) => (
                            <div
                                onClick={(e) => {
                                    e.preventDefault();
                                    openAt(index);
                                }}
                                style={{
                                    borderRadius: 10,
                                    overflow: "hidden",
                                    border: "1px solid rgba(255,255,255,0.10)",
                                }}
                            >
                                <a
                                    href={it.src}
                                    data-pswp
                                    data-pswp-width={it.w ?? 512}
                                    data-pswp-height={it.h ?? 512}
                                    style={{ display: "block", borderRadius: 10, overflow: "hidden" }}
                                >
                                    <RetryingImage
                                        src={it.thumb || it.src}
                                        alt={it.name}
                                        loading="lazy"
                                        decoding="auto"
                                        style={{
                                            width: "100%",
                                            aspectRatio: `${thumbnailWidth} / ${thumbnailHeight}`,
                                            objectFit: "cover",
                                            display: "block",
                                        }}
                                    />
                                </a>
                            </div>
                        )}
                    />
                </>
            )}

            <style>{`
        .grid {
          display: grid;
          grid-template-columns: repeat(auto-fill, minmax(${effectiveThumbnailSize}px, 1fr));
          gap: 10px;
          padding: 4px;
        }
      `}</style>
        </div >
    );
}
