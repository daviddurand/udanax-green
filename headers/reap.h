/* Copyright (c) 1979-1999 Udanax.com. All rights reserved.

* This code is licensed under the terms of The Udanax Open-Source License,
* which contains precisely the terms of the X11 License.  The full text of
* The Udanax Open-Source License can be found in the distribution in the file
* license.html.  If this file is absent, a copy can be found at
* http://udanax.xanadu.com/license.html and http://www.udanax.com/license.html
*/
/* age values; whether a crum is reserved is a separate flag (reserved) */
/* Fixed: RESERVED used to be the age 0xff, and the grim reaper's age++ made
   crums it could not reap RESERVED for good after 254 passes (never reaped
   again; freecrum() of them aborted, e.g. when writing enfilades out). */
#ifndef NEW
#define NEW 0
#define OLD 1       /* set this as you wish, age */
                    /*  up to it from NEW */
#define AGEMAX 0xff /* ages stop here */
#endif
