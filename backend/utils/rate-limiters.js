import rateLimit from "express-rate-limit";

// jendela 15 menit
const RATE_LIMIT_WINDOW_MS = 15 * 60 * 1000;

// pesan limit
const RATE_LIMIT_RESPONSE = { message: "Too many requests. Please try again later." };

// limit user
export const userApiRateLimiter = rateLimit({
    windowMs: RATE_LIMIT_WINDOW_MS,
    limit: 2000,
    standardHeaders: "draft-8",
    legacyHeaders: false,
    message: RATE_LIMIT_RESPONSE,
});

// limit auth
export const authRateLimiter = rateLimit({
    windowMs: RATE_LIMIT_WINDOW_MS,
    limit: 100,
    standardHeaders: "draft-8",
    legacyHeaders: false,
    message: RATE_LIMIT_RESPONSE,
});
