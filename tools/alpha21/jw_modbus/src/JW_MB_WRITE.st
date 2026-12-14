(* JW_MB_WRITE: escribe en un esclavo Modbus RTU por el RS-485 (Serial2) del JWPLC Basic.
   Un flanco de subida de REQ toma DATA y encola el pedido; el bus lo envía en su turno.
   FC 5 (una bobina): DATA[0] bit 0.  FC 6 (un registro): DATA[0].
   FC 15 (bobinas): QTY 1..1968, bit i en DATA[i / 16], bit i MOD 16.
   FC 16 (registros): QTY 1..123, un registro por palabra.
   DONE o ERROR duran un scan; STATUS guarda el último resultado (mismos códigos que JW_MB_READ). *)
FUNCTION_BLOCK JW_MB_WRITE
VAR_INPUT
  REQ : BOOL;
  UNIT : USINT := 1;
  FC : USINT := 16;
  ADDR : UINT;
  QTY : UINT := 1;
  TIMEOUT_MS : UINT := 250;
  DATA : ARRAY[0..124] OF WORD;
END_VAR
VAR_OUTPUT
  DONE : BOOL;
  BUSY : BOOL;
  ERROR : BOOL;
  STATUS : WORD;
END_VAR
VAR
  REQ_PREV : BOOL;
  PENDING : BOOL;
  JOB_ID : UINT;
END_VAR
{external
#if defined(JWPLC_BASIC)
  uint16_t jwplc_mb_job_submit(uint8_t, uint8_t, uint16_t, uint16_t, const uint16_t *, uint16_t, uint16_t *);
  uint8_t jwplc_mb_job_poll(uint16_t, uint16_t *, uint16_t, uint16_t *);
#endif
  DONE = false;
  ERROR = false;
  const bool req = REQ;
  if (req && !REQ_PREV && !BUSY)
  {
    PENDING = true;
    BUSY = true;
  }
  REQ_PREV = req;

  if (PENDING)
  {
#if defined(JWPLC_BASIC)
    static uint16_t buffer[125];
    const uint8_t fc = FC;
    const uint16_t qty = (fc == 5 || fc == 6) ? 1 : (uint16_t)QTY;
    const uint16_t words = (fc == 15) ? (uint16_t)((qty + 15) / 16) : qty;
    for (uint16_t i = 0; i < words && i < 125; ++i)
    {
      buffer[i] = DATA[i];
    }
    uint16_t status = 0;
    const bool write = fc == 5 || fc == 6 || fc == 15 || fc == 16;
    const uint16_t id = write ? jwplc_mb_job_submit(UNIT, fc, ADDR, qty, buffer, TIMEOUT_MS, &status) : 0;
    if (!write)
    {
      status = 128;
    }
#else
    const uint16_t id = 0;
    const uint16_t status = 130;
#endif
    if (id != 0)
    {
      JOB_ID = id;
      PENDING = false;
    }
    else if (status != 0)
    {
      PENDING = false;
      BUSY = false;
      ERROR = true;
      STATUS = status;
    }
  }
#if defined(JWPLC_BASIC)
  else if (BUSY)
  {
    uint16_t status = 0;
    const uint8_t state = jwplc_mb_job_poll(JOB_ID, nullptr, 0, &status);
    if (state != 0)
    {
      BUSY = false;
      JOB_ID = 0;
      STATUS = status;
      if (status == 0)
      {
        DONE = true;
      }
      else
      {
        ERROR = true;
      }
    }
  }
#endif
}
END_FUNCTION_BLOCK
